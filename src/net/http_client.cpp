// SPDX-License-Identifier: GPL-2.0-or-later
#include "http_client.hpp"

#include "../core/url.hpp"
#include "../secrets/credential_store.hpp"

#include <plugin-support.h>
#include <obs-module.h>

#include <QCoreApplication>
#include <QMetaObject>

#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>

namespace blufox {

namespace {

constexpr size_t kMaxResponseBytes = 1024 * 1024;
std::atomic<bool> g_abort{false};

struct BodySink {
	std::string *body = nullptr;
	size_t maxBytes = 0;
};

size_t writeBody(char *ptr, size_t size, size_t nmemb, void *userdata)
{
	auto *sink = static_cast<BodySink *>(userdata);
	const size_t bytes = size * nmemb;
	if (sink->body->size() + bytes > sink->maxBytes)
		return 0; // makes curl fail with CURLE_WRITE_ERROR
	sink->body->append(ptr, bytes);
	return bytes;
}

struct HeaderSink {
	int *retryAfter = nullptr;
	std::string *contentType = nullptr;
};

// True when 'line' starts with 'name' (lowercase, with the colon), any case.
bool headerIs(const std::string &line, const std::string &name)
{
	if (line.size() <= name.size())
		return false;
	for (size_t i = 0; i < name.size(); ++i)
		if (std::tolower(static_cast<unsigned char>(line[i])) != name[i])
			return false;
	return true;
}

size_t readHeader(char *buffer, size_t size, size_t nitems, void *userdata)
{
	auto *sink = static_cast<HeaderSink *>(userdata);
	const size_t bytes = size * nitems;
	std::string line(buffer, bytes);
	const std::string retryAfter = "retry-after:";
	const std::string contentType = "content-type:";
	if (headerIs(line, retryAfter)) {
		const long v = std::strtol(line.c_str() + retryAfter.size(), nullptr, 10);
		if (v > 0 && v < 3600)
			*sink->retryAfter = static_cast<int>(v);
	} else if (headerIs(line, contentType)) {
		*sink->contentType = line.substr(contentType.size(), 200);
	}
	return bytes;
}

int progress(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	return g_abort.load() ? 1 : 0;
}

} // namespace

HttpClient &HttpClient::instance()
{
	static HttpClient client;
	return client;
}

std::string HttpClient::userAgent()
{
	return std::string("BluFoxLiveOBS/") + PLUGIN_VERSION;
}

void HttpClient::start()
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (started_)
		return;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	g_abort = false;
	stopping_ = false;
	started_ = true;
	thread_ = std::thread([this] { run(); });
}

void HttpClient::shutdown()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!started_)
			return;
		stopping_ = true;
		g_abort = true;
		for (auto &job : jobs_)
			secrets::wipe(job.request.bearerToken);
		jobs_.clear();
	}
	cv_.notify_all();
	if (thread_.joinable())
		thread_.join();
	curl_global_cleanup();
	std::lock_guard<std::mutex> lock(mutex_);
	started_ = false;
}

void HttpClient::send(HttpRequest request, QObject *context, Callback callback)
{
	const bool tokenElsewhere = !request.bearerToken.empty() && !mayCarryBluFoxToken(request.url);
	if (tokenElsewhere)
		secrets::wipe(request.bearerToken);
	if (tokenElsewhere || !isAllowedHttpsUrl(request.url, request.allowlist)) {
		// Never sent. Logged without the query string.
		obs_log(LOG_WARNING, "blocked a request to a host that is not on the allowlist");
		HttpResponse blocked;
		blocked.error = "blocked";
		QPointer<QObject> ctx(context);
		QMetaObject::invokeMethod(
			QCoreApplication::instance(),
			[ctx, callback, blocked] {
				if (ctx && callback)
					callback(blocked);
			},
			Qt::QueuedConnection);
		return;
	}
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!started_ || stopping_)
			return;
		jobs_.push_back(Job{std::move(request), QPointer<QObject>(context), std::move(callback)});
	}
	cv_.notify_one();
}

void HttpClient::run()
{
	while (true) {
		Job job;
		{
			std::unique_lock<std::mutex> lock(mutex_);
			cv_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
			if (stopping_)
				return;
			job = std::move(jobs_.front());
			jobs_.pop_front();
		}
		HttpResponse response = perform(job.request);
		secrets::wipe(job.request.bearerToken);

		QPointer<QObject> ctx = job.context;
		Callback cb = std::move(job.callback);
		QCoreApplication *app = QCoreApplication::instance();
		if (!app)
			continue;
		QMetaObject::invokeMethod(
			app,
			[ctx, cb, response] {
				// Runs on the main thread, where 'ctx' is also deleted, so this
				// check can not race with its destruction.
				if (ctx && cb)
					cb(response);
			},
			Qt::QueuedConnection);
	}
}

HttpResponse HttpClient::perform(const HttpRequest &request)
{
	HttpResponse response;
	// Checked again on the worker thread, right before the transfer.
	if (!isAllowedHttpsUrl(request.url, request.allowlist) ||
	    (!request.bearerToken.empty() && !mayCarryBluFoxToken(request.url))) {
		response.error = "blocked";
		return response;
	}

	CURL *curl = curl_easy_init();
	if (!curl) {
		response.error = "curl_easy_init failed";
		return response;
	}

	struct curl_slist *headers = nullptr;
	headers = curl_slist_append(headers, ("Accept: " + request.accept).c_str());
	std::string auth;
	if (!request.bearerToken.empty()) {
		auth = "Authorization: Bearer " + request.bearerToken;
		headers = curl_slist_append(headers, auth.c_str());
		secrets::wipe(auth);
	}
	const bool hasBody = request.method == "POST" || request.method == "PUT" || request.method == "PATCH";
	if (hasBody) {
		// "Content-Type:" with no value removes curl's form default for an empty body.
		headers = curl_slist_append(headers,
					    request.body.empty() ? "Content-Type:" : "Content-Type: application/json");
	}

	const std::string ua = userAgent();
	BodySink body{&response.body, (std::min)(request.maxBytes, kMaxResponseBytes)}; // (): windows.h min macro
	HeaderSink header{&response.retryAfterSeconds, &response.contentType};
	curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
	curl_easy_setopt(curl, CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2));
#ifdef _WIN32
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
#endif
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, ua.c_str());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBody);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
	curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, readHeader);
	curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
	if (hasBody) {
		curl_easy_setopt(curl, CURLOPT_POST, 1L);
		if (request.method != "POST")
			curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
	} else if (request.method == "DELETE") {
		curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
	}

	const CURLcode code = curl_easy_perform(curl);
	if (code == CURLE_OK) {
		long status = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		response.status = static_cast<int>(status);
	} else {
		response.error = curl_easy_strerror(code);
		response.body.clear();
	}
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);
	return response;
}

} // namespace blufox
