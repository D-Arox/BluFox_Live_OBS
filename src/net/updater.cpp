// SPDX-License-Identifier: GPL-2.0-or-later
#include "updater.hpp"
#include "http_client.hpp"

#include "../core/sha256.hpp"
#include "../core/url.hpp"
#include "../core/version.hpp"
#include "../multistream/output_manager.hpp"

#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>

#include <curl/curl.h>

#include <cctype>
#include <functional>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace blufox {

namespace {

constexpr const char *kReleaseByTagUrl = "https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases/tags/";

std::mutex g_threadMutex;
std::thread g_thread;

void joinWorker()
{
	std::lock_guard<std::mutex> lock(g_threadMutex);
	if (g_thread.joinable())
		g_thread.join();
}

void runWorker(std::function<void()> fn)
{
	joinWorker();
	std::lock_guard<std::mutex> lock(g_threadMutex);
	g_thread = std::thread(std::move(fn));
}

QString updateDir()
{
	return QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
		.filePath(QStringLiteral("BluFoxLiveUpdate"));
}

struct Sink {
	QFile *file = nullptr; // or
	std::string *memory = nullptr;
	Sha256 hash;
	long long bytes = 0;
	long long maxBytes = 0;
	int status = 0;
	bool discard = false; // a redirect's own body
	bool tooLarge = false;
	std::string location;
	std::function<void(long long)> progress;
	std::atomic<bool> *abort = nullptr;
};

size_t onBody(char *ptr, size_t size, size_t nmemb, void *userdata)
{
	auto *s = static_cast<Sink *>(userdata);
	const size_t n = size * nmemb;
	if (s->discard)
		return n;
	if (s->bytes + static_cast<long long>(n) > s->maxBytes) {
		s->tooLarge = true;
		return 0;
	}
	if (s->file && s->file->write(ptr, static_cast<qint64>(n)) != static_cast<qint64>(n))
		return 0;
	if (s->memory)
		s->memory->append(ptr, n);
	s->hash.update(ptr, n);
	s->bytes += static_cast<long long>(n);
	if (s->progress)
		s->progress(s->bytes);
	return n;
}

size_t onHeader(char *buffer, size_t size, size_t nitems, void *userdata)
{
	auto *s = static_cast<Sink *>(userdata);
	const size_t n = size * nitems;
	std::string line(buffer, n);
	while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
		line.pop_back();
	if (line.rfind("HTTP/", 0) == 0) {
		const size_t space = line.find(' ');
		s->status = space == std::string::npos ? 0 : std::atoi(line.c_str() + space + 1);
		s->discard = s->status >= 300 && s->status < 400;
		s->location.clear();
	} else if (line.size() > 9) {
		std::string name = line.substr(0, 9);
		for (char &c : name)
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		if (name == "location:") {
			std::string v = line.substr(9);
			while (!v.empty() && v.front() == ' ')
				v.erase(v.begin());
			s->location = v.substr(0, 4096);
		}
	}
	return n;
}

int onProgress(void *userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	auto *s = static_cast<Sink *>(userdata);
	return s->abort && s->abort->load() ? 1 : 0;
}

// One GET without following redirects. Returns false on transport errors.
bool getOnce(const std::string &url, Sink &sink, std::string &error)
{
	CURL *curl = curl_easy_init();
	if (!curl) {
		error = "init";
		return false;
	}
	const std::string ua = HttpClient::userAgent();
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
	// Redirects are checked by hand (see download()), never followed by curl.
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
	curl_easy_setopt(curl, CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2));
#ifdef _WIN32
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
#endif
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
	// A slow line still finishes; a stalled one gives up.
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, ua.c_str());
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onBody);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
	curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, onHeader);
	curl_easy_setopt(curl, CURLOPT_HEADERDATA, &sink);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onProgress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &sink);
	const CURLcode code = curl_easy_perform(curl);
	curl_easy_cleanup(curl);
	if (code != CURLE_OK) {
		error = sink.tooLarge ? "too-large" : curl_easy_strerror(code);
		return false;
	}
	return true;
}

// A release file: github.com, then at most the one redirect to GitHub's
// file storage. Anything else is refused before it is requested.
bool download(const std::string &url, Sink &sink, std::string &error)
{
	if (!isReleaseDownloadUrl(url)) {
		error = "blocked";
		return false;
	}
	std::string next = url;
	for (int hop = 0; hop < 2; ++hop) {
		if (sink.file) {
			sink.file->seek(0);
			sink.file->resize(0);
		}
		if (sink.memory)
			sink.memory->clear();
		sink.hash = Sha256();
		sink.bytes = 0;
		if (!getOnce(next, sink, error))
			return false;
		if (sink.status == 200)
			return true;
		const bool redirect = sink.status == 301 || sink.status == 302 || sink.status == 303 ||
				      sink.status == 307 || sink.status == 308;
		if (!redirect || hop > 0 || !isReleaseRedirectUrl(sink.location)) {
			error = redirect ? "blocked-redirect" : "status";
			return false;
		}
		next = sink.location;
	}
	error = "redirects";
	return false;
}

QString errorKeyFor(const std::string &error)
{
	if (error == "blocked" || error == "blocked-redirect")
		return QStringLiteral("Update.Error.Blocked");
	if (error == "too-large")
		return QStringLiteral("Update.Error.Download");
	return QStringLiteral("Update.Error.Download");
}

#ifdef _WIN32
QWidget *obsMainWindow()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}
#endif

} // namespace

Updater &Updater::instance()
{
	static Updater *u = new Updater();
	return *u;
}

bool Updater::supported()
{
#ifdef _WIN32
	return true;
#else
	return false;
#endif
}

UpdateBlock Updater::block() const
{
	LiveActivity a;
	OutputManager &om = OutputManager::instance();
	if (om.frontendReady()) {
		a.streaming = obs_frontend_streaming_active();
		a.recording = obs_frontend_recording_active();
	}
	a.extraOutputs = om.anyActive();
	return updateBlock(a);
}

void Updater::setState(State s, const QString &errorKey)
{
	state_ = s;
	errorKey_ = errorKey;
	emit changed();
}

void Updater::start(const QString &tag)
{
	if (!supported() || state_ == State::Fetching || state_ == State::Downloading || state_ == State::Waiting)
		return;
	if (!isSafeReleaseTag(tag.toStdString())) {
		setState(State::Failed, QStringLiteral("Update.Error.Download"));
		return;
	}
	if (block() != UpdateBlock::None) {
		setState(State::Failed, QStringLiteral("Update.Blocked.Live"));
		return;
	}
	tag_ = tag;
	progress_ = 0;
	++generation_;
	abort_ = std::make_shared<std::atomic<bool>>(false);
	setState(State::Fetching);
	fetchRelease();
}

void Updater::cancel()
{
	if (abort_)
		abort_->store(true);
	++generation_;
	if (state_ == State::Fetching || state_ == State::Downloading)
		setState(State::Idle);
}

void Updater::fetchRelease()
{
	HttpRequest req;
	req.url = std::string(kReleaseByTagUrl) + tag_.toStdString();
	req.accept = "application/vnd.github+json";
	req.allowlist = updateCheckAllowlist();
	const int gen = generation_;
	HttpClient::instance().send(std::move(req), this, [this, gen](const HttpResponse &r) {
		if (gen != generation_)
			return;
		if (r.status != 200) {
			setState(State::Failed, QStringLiteral("Update.Error.Download"));
			return;
		}
		const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(r.body)).object();
		if (o.value("tag_name").toString() != tag_ || o.value("draft").toBool(false)) {
			setState(State::Failed, QStringLiteral("Update.Error.Download"));
			return;
		}
		ReleaseInfo info;
		info.tag = tag_.toStdString();
		for (const QJsonValue &a : o.value("assets").toArray())
			info.assets.push_back(a.toObject().value("name").toString().left(128).toStdString());
		info.notes = o.value("body").toString().left(64 * 1024).toStdString();
		if (!hasAsset(info, kWindowsSetupAsset)) {
			setState(State::Failed, QStringLiteral("Update.Error.NoSetup"));
			return;
		}
		downloadChecksums(info.notes, hasAsset(info, kChecksumsAsset));
	});
}

void Updater::downloadChecksums(const std::string &notes, bool hasAsset)
{
	const std::string fromNotes = findChecksum(notes, kWindowsSetupAsset);
	if (!hasAsset) {
		downloadSetup(std::string(), fromNotes);
		return;
	}
	const std::string url = releaseAssetUrl(tag_.toStdString(), kChecksumsAsset);
	const int gen = generation_;
	auto abort = abort_;
	runWorker([this, url, gen, abort, fromNotes] {
		auto body = std::make_shared<std::string>();
		Sink sink;
		sink.memory = body.get();
		sink.maxBytes = kMaxChecksumsBytes;
		sink.abort = abort.get();
		std::string error;
		const bool ok = download(url, sink, error);
		QMetaObject::invokeMethod(
			this,
			[this, gen, ok, body, fromNotes, error] {
				if (gen != generation_)
					return;
				if (!ok) {
					setState(State::Failed, errorKeyFor(error));
					return;
				}
				downloadSetup(findChecksum(*body, kWindowsSetupAsset), fromNotes);
			},
			Qt::QueuedConnection);
	});
}

void Updater::downloadSetup(const std::string &fromAsset, const std::string &fromNotes)
{
	// Nothing is downloaded without a published checksum to compare with.
	if (!isSha256Hex(fromAsset) && !isSha256Hex(fromNotes)) {
		setState(State::Failed, QStringLiteral("Update.Error.NoChecksum"));
		return;
	}
	if (isSha256Hex(fromAsset) && isSha256Hex(fromNotes) &&
	    verifyChecksum(fromAsset, fromAsset, fromNotes) == ChecksumVerdict::Conflict) {
		setState(State::Failed, QStringLiteral("Update.Error.Checksum"));
		return;
	}
	QDir().mkpath(updateDir());
	path_ = QDir(updateDir()).filePath(QStringLiteral("BluFox-Live-OBS-%1-setup.exe").arg(tag_));
	const std::string url = releaseAssetUrl(tag_.toStdString(), kWindowsSetupAsset);
	const QString path = path_;
	const int gen = generation_;
	auto abort = abort_;
	progress_ = 0;
	setState(State::Downloading);
	QPointer<Updater> self(this);
	runWorker([this, self, url, path, gen, abort, fromAsset, fromNotes] {
		QFile file(path);
		std::string error;
		bool ok = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
		std::string actual;
		if (ok) {
			Sink sink;
			sink.file = &file;
			sink.maxBytes = kMaxSetupBytes;
			sink.abort = abort.get();
			int lastPct = -1;
			// GitHub does not always send a length; 3 MB is about our setup.
			sink.progress = [&, gen](long long bytes) {
				const int pct = static_cast<int>(qMin<long long>(99, bytes * 100 / (3 * 1024 * 1024)));
				if (pct == lastPct)
					return;
				lastPct = pct;
				QMetaObject::invokeMethod(
					self,
					[this, gen, pct] {
						if (gen != generation_ || state_ != State::Downloading)
							return;
						progress_ = qMax(progress_, pct);
						emit changed();
					},
					Qt::QueuedConnection);
			};
			ok = download(url, sink, error);
			actual = sink.hash.hexDigest();
			file.close();
		} else {
			error = "file";
		}
		QMetaObject::invokeMethod(
			self,
			[this, gen, ok, error, actual, fromAsset, fromNotes, path] {
				if (gen != generation_) {
					QFile::remove(path);
					return;
				}
				if (!ok) {
					QFile::remove(path);
					setState(State::Failed, errorKeyFor(error));
					return;
				}
				const ChecksumVerdict v = verifyChecksum(actual, fromAsset, fromNotes);
				if (v != ChecksumVerdict::Match) {
					// Never kept, never run.
					QFile::remove(path);
					setState(State::Failed, QStringLiteral("Update.Error.Checksum"));
					return;
				}
				expected_ = isSha256Hex(fromAsset) ? fromAsset : fromNotes;
				progress_ = 100;
				setState(State::Ready);
			},
			Qt::QueuedConnection);
	});
}

void Updater::installAndRestart(bool reopenObs)
{
	if (state_ != State::Ready)
		return;
	if (block() != UpdateBlock::None) {
		emit changed();
		return;
	}
	// Checked again right before it runs: the file sat in the temp folder.
	{
		QFile file(path_);
		Sha256 hash;
		if (!file.open(QIODevice::ReadOnly)) {
			setState(State::Failed, QStringLiteral("Update.Error.Checksum"));
			return;
		}
		while (!file.atEnd()) {
			const QByteArray chunk = file.read(256 * 1024);
			hash.update(chunk.constData(), static_cast<size_t>(chunk.size()));
		}
		if (verifyChecksum(hash.hexDigest(), expected_, std::string()) != ChecksumVerdict::Match) {
			file.close();
			QFile::remove(path_);
			setState(State::Failed, QStringLiteral("Update.Error.Checksum"));
			return;
		}
	}
#ifdef _WIN32
	const DWORD pid = GetCurrentProcessId();
	const std::wstring eventName = L"Local\\BluFoxLiveUpdate-" + std::to_wstring(pid);
	HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());
	if (!ev) {
		setState(State::Failed, QStringLiteral("Update.Error.Start"));
		return;
	}
	// /SILENT shows only Inno's progress window. The setup asks Windows for
	// admin rights, sets the event once it runs, then waits for this OBS to
	// close (/WAITPID). /REOPENOBS=1 starts OBS again as the original user.
	std::wstring params = L"/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /WAITPID=" +
			      std::to_wstring(pid) + L" /UPDATEEVENT=" + eventName;
	if (reopenObs)
		params += L" /REOPENOBS=1";
	const std::wstring file = QDir::toNativeSeparators(path_).toStdWString();
	SHELLEXECUTEINFOW sei = {};
	sei.cbSize = sizeof(sei);
	sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
	sei.lpVerb = L"open";
	sei.lpFile = file.c_str();
	sei.lpParameters = params.c_str();
	sei.nShow = SW_SHOWNORMAL;
	if (!ShellExecuteExW(&sei) || !sei.hProcess) {
		CloseHandle(ev);
		setState(State::Failed, QStringLiteral("Update.Error.Start"));
		return;
	}
	event_ = ev;
	process_ = sei.hProcess;
	watchTicks_ = 0;
	setState(State::Waiting);
	watchInstaller();
#else
	(void)reopenObs;
#endif
}

void Updater::watchInstaller()
{
#ifdef _WIN32
	if (state_ != State::Waiting || !event_ || !process_)
		return;
	if (WaitForSingleObject(static_cast<HANDLE>(event_), 0) == WAIT_OBJECT_0) {
		// The setup runs with admin rights and waits for OBS: close OBS.
		CloseHandle(static_cast<HANDLE>(event_));
		CloseHandle(static_cast<HANDLE>(process_));
		event_ = process_ = nullptr;
		obs_log(LOG_INFO, "update %s: closing OBS so the setup can finish", tag_.toUtf8().constData());
		if (QWidget *main = obsMainWindow())
			QMetaObject::invokeMethod(main, "close", Qt::QueuedConnection);
		return;
	}
	if (WaitForSingleObject(static_cast<HANDLE>(process_), 0) == WAIT_OBJECT_0) {
		// The setup ended before it got admin rights (the Windows prompt was
		// declined): OBS stays open and the update can be started again.
		CloseHandle(static_cast<HANDLE>(event_));
		CloseHandle(static_cast<HANDLE>(process_));
		event_ = process_ = nullptr;
		setState(State::Ready, QStringLiteral("Update.Error.Declined"));
		return;
	}
	++watchTicks_;
	QTimer::singleShot(250, this, &Updater::watchInstaller);
#endif
}

void Updater::cleanUp()
{
	if (state_ == State::Ready || state_ == State::Waiting || state_ == State::Downloading)
		return;
	QDir dir(updateDir());
	if (!dir.exists())
		return;
	for (const QString &name : dir.entryList({QStringLiteral("BluFox-Live-OBS-*-setup.exe")}, QDir::Files))
		dir.remove(name);
}

void Updater::shutdown()
{
	if (abort_)
		abort_->store(true);
	++generation_;
	joinWorker();
#ifdef _WIN32
	if (event_)
		CloseHandle(static_cast<HANDLE>(event_));
	if (process_)
		CloseHandle(static_cast<HANDLE>(process_));
	event_ = process_ = nullptr;
#endif
}

} // namespace blufox
