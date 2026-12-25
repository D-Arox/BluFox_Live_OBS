// SPDX-License-Identifier: GPL-2.0-or-later
#include "blufox_api.hpp"
#include "http_client.hpp"

#include "../core/url.hpp"
#include "../secrets/credential_store.hpp"
#include "../secrets/secret_worker.hpp"

#include <plugin-support.h>
#include <obs-module.h>

#include "../core/activity.hpp"
#include "../core/avatar.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSysInfo>

#include <cstdlib>

namespace blufox {

namespace {

constexpr const char *kDefaultBase = "https://api.blufox-studio.com/api/v1/obs/";
constexpr const char *kTokenAccount = "blufox-token";
constexpr const char *kClientId = "blufox-live-obs";
constexpr int kSummaryIntervalMs = 20000; // the contract asks for 15 to 30 s
constexpr const char *kTokenPrefix = "bflo_";

std::string apiBase()
{
	// Developers can point the plugin at a staging host, but only one that is
	// on the same allowlist.
	if (const char *env = std::getenv("BLUFOX_LIVE_API_BASE")) {
		std::string base(env);
		if (!base.empty() && base.back() != '/')
			base.push_back('/');
		if (isAllowedHttpsUrl(base, blufoxAllowlist()))
			return base;
	}
	return kDefaultBase;
}

QString platformName()
{
#if defined(_WIN32)
	return QStringLiteral("windows");
#elif defined(__APPLE__)
	return QStringLiteral("macos");
#else
	return QStringLiteral("linux");
#endif
}

// The contract allows up to 32 characters: letters, digits, space, . _ + ( ) -
QString versionField(const QString &in)
{
	QString out;
	for (const QChar c : in) {
		if (c.isLetterOrNumber() && c.unicode() < 128)
			out += c;
		else if (QStringLiteral(" ._+()-").contains(c))
			out += c;
		if (out.size() >= 32)
			break;
	}
	return out;
}

QDateTime parseTime(const QJsonValue &v)
{
	if (!v.isString())
		return QDateTime();
	return QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
}

int nullableInt(const QJsonValue &v)
{
	return v.isDouble() ? qMax(0, v.toInt()) : -1;
}

QJsonObject parseObject(const QByteArray &body)
{
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	return doc.isObject() ? doc.object() : QJsonObject();
}

// A picture from the image host: PNG or JPEG by its first bytes, matching its
// Content-Type, at most kMaxAvatarSide pixels a side. Null otherwise.
QImage decodeImage(const HttpResponse &r)
{
	if (r.body.empty())
		return QImage();
	const auto *bytes = reinterpret_cast<const unsigned char *>(r.body.data());
	const ImageType type = sniffImageType(bytes, r.body.size());
	if (!isAcceptedImage(r.contentType, type))
		return QImage();
	QByteArray data = QByteArray::fromStdString(r.body);
	QBuffer buffer(&data);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer, type == ImageType::Png ? "png" : "jpeg");
	reader.setDecideFormatFromContent(false);
	const QSize size = reader.size();
	if (!size.isValid() || size.width() > kMaxAvatarSide || size.height() > kMaxAvatarSide)
		return QImage();
	return reader.read();
}

} // namespace

BluFoxApi &BluFoxApi::instance()
{
	static BluFoxApi *api = new BluFoxApi();
	return *api;
}

BluFoxApi::BluFoxApi()
{
	chatTimer_.setSingleShot(true);
	connect(&chatTimer_, &QTimer::timeout, this, &BluFoxApi::pollChat);
	devicePollTimer_.setSingleShot(true);
	connect(&devicePollTimer_, &QTimer::timeout, this, &BluFoxApi::pollDeviceToken);
	summaryTimer_.setInterval(kSummaryIntervalMs);
	connect(&summaryTimer_, &QTimer::timeout, this, &BluFoxApi::refreshSummary);
}

QString BluFoxApi::dashboardUrl()
{
	return QStringLiteral("https://stream.blufox-studio.com/");
}

std::string BluFoxApi::endpoint(const char *path) const
{
	return apiBase() + path;
}

void BluFoxApi::post(const char *path, const QByteArray &json, std::function<void(int, const QByteArray &)> done,
		     bool auth)
{
	HttpRequest req;
	req.method = "POST";
	req.url = endpoint(path);
	req.body = json.toStdString();
	if (auth)
		req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	HttpClient::instance().send(std::move(req), this, [done](const HttpResponse &r) {
		done(r.status, QByteArray::fromStdString(r.body));
	});
}

void BluFoxApi::get(const char *path, std::function<void(int, const QByteArray &)> done)
{
	HttpRequest req;
	req.url = endpoint(path);
	req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	HttpClient::instance().send(std::move(req), this, [done](const HttpResponse &r) {
		done(r.status, QByteArray::fromStdString(r.body));
	});
}

void BluFoxApi::setToken(std::string token)
{
	const bool was = isSignedIn();
	secrets::wipe(token_);
	token_ = std::move(token);
	if (was != isSignedIn()) {
		emit signedInChanged(isSignedIn());
		if (isSignedIn() && polling_)
			summaryTimer_.start();
		if (!isSignedIn()) {
			summaryTimer_.stop();
			summary_ = ChannelSummary();
			avatarUrl_.clear();
			avatar_ = QImage();
			emit summaryUpdated();
			emit avatarUpdated();
		}
		// A new connection may have the chat permission the old one lacked.
		chatTimer_.stop();
		chatInFlight_ = false;
		chatCursor_.clear();
		chat_.clear();
		chatFailures_ = 0;
		setChatState(ChatState::Off);
		emit chatUpdated();
		if (isSignedIn() && chatActive_)
			setChatActive(true);
	}
}

bool BluFoxApi::handleAuthFailure(int status)
{
	if (status != 401)
		return false;
	// The token was revoked in Settings > Connected apps, or expired.
	secrets::Worker::instance().remove(kTokenAccount);
	setToken({});
	emit tokenRejected();
	return true;
}

void BluFoxApi::loadStoredToken()
{
	secrets::Worker::instance().load(kTokenAccount, this, [this](std::optional<std::string> stored) {
		if (!stored || stored->empty() || isSignedIn())
			return;
		setToken(std::move(*stored));
		if (polling_)
			refreshSummary();
	});
}

void BluFoxApi::startDeviceLogin()
{
	cancelDeviceLogin();
	QJsonObject body;
	body["client_id"] = kClientId;
	// Shown on the confirm page and in Connected apps. Nothing else about the PC.
	body["platform"] = platformName();
	body["obs_version"] = versionField(QString::fromUtf8(obs_get_version_string()));
	body["plugin_version"] = versionField(QString::fromUtf8(PLUGIN_VERSION));
	post(
		"device/code", QJsonDocument(body).toJson(QJsonDocument::Compact),
		[this](int status, const QByteArray &data) {
			const QJsonObject o = parseObject(data);
			const QString userCode = o["user_code"].toString();
			const QString uri = o["verification_uri"].toString();
			const QString complete = o["verification_uri_complete"].toString();
			const QString deviceCode = o["device_code"].toString();
			const int expiresIn = o["expires_in"].toInt(600);
			if (status != 200 || userCode.isEmpty() || deviceCode.isEmpty() ||
			    !isAllowedHttpsUrl(uri.toStdString(), blufoxAllowlist())) {
				emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Unreachable"));
				return;
			}
			deviceCode_ = deviceCode.toStdString();
			pollIntervalMs_ = qBound(1, o["interval"].toInt(5), 60) * 1000;
			deviceExpiresAtMs_ = QDateTime::currentMSecsSinceEpoch() + qint64(expiresIn) * 1000;
			const QString openUri = isAllowedHttpsUrl(complete.toStdString(), blufoxAllowlist()) ? complete
													     : uri;
			emit deviceCodeReady(userCode.left(16), uri, openUri, expiresIn);
			devicePollTimer_.start(pollIntervalMs_);
		},
		false);
}

void BluFoxApi::cancelDeviceLogin()
{
	devicePollTimer_.stop();
	secrets::wipe(deviceCode_);
}

void BluFoxApi::pollDeviceToken()
{
	if (deviceCode_.empty())
		return;
	if (QDateTime::currentMSecsSinceEpoch() > deviceExpiresAtMs_) {
		cancelDeviceLogin();
		emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Expired"));
		return;
	}
	QJsonObject body;
	body["grant_type"] = "urn:ietf:params:oauth:grant-type:device_code";
	body["device_code"] = QString::fromStdString(deviceCode_);
	body["client_id"] = kClientId;
	post(
		"device/token", QJsonDocument(body).toJson(QJsonDocument::Compact),
		[this](int status, const QByteArray &data) {
			if (deviceCode_.empty())
				return; // cancelled meanwhile
			const QJsonObject o = parseObject(data);
			if (status == 200) {
				std::string token = o["access_token"].toString().toStdString();
				if (token.rfind(kTokenPrefix, 0) != 0 || token.size() > 256 ||
				    o["token_type"].toString().compare("bearer", Qt::CaseInsensitive) != 0) {
					cancelDeviceLogin();
					emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Unreachable"));
					return;
				}
				cancelDeviceLogin();
				secrets::Worker::instance().store(kTokenAccount, token, this, [this](bool stored) {
					if (!stored)
						emit actionFinished("signin", false, "SignIn.Warning.NotStored");
				});
				setToken(std::move(token));
				emit deviceLoginFinished(true, QString());
				refreshSummary();
				return;
			}
			const QString error = o["error"].toString();
			if (error == "authorization_pending") {
				devicePollTimer_.start(pollIntervalMs_);
			} else if (error == "slow_down") {
				// RFC 8628, section 3.5: add 5 s; the server also sends the new interval.
				const int given = o["interval"].toInt(0);
				pollIntervalMs_ = given > 0 ? qBound(1, given, 120) * 1000 : pollIntervalMs_ + 5000;
				devicePollTimer_.start(pollIntervalMs_);
			} else if (error == "access_denied") {
				cancelDeviceLogin();
				emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Denied"));
			} else if (error == "expired_token") {
				cancelDeviceLogin();
				emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Expired"));
			} else if (error == "invalid_client" || error == "unsupported_grant_type") {
				cancelDeviceLogin();
				emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Unreachable"));
			} else if (status == 0 || status >= 500 || status == 429) {
				// Network trouble: keep trying until the code expires.
				devicePollTimer_.start(pollIntervalMs_ + 5000);
			} else {
				cancelDeviceLogin();
				emit deviceLoginFinished(false, QStringLiteral("SignIn.Error.Unreachable"));
			}
		},
		false);
}

void BluFoxApi::signOut()
{
	if (isSignedIn()) {
		// Best effort: the token is forgotten locally whatever the server says.
		post("token/revoke", QByteArray("{}"), [](int, const QByteArray &) {});
	}
	secrets::Worker::instance().remove(kTokenAccount);
	setToken({});
}

void BluFoxApi::setPolling(bool active)
{
	polling_ = active;
	if (active && isSignedIn()) {
		summaryTimer_.start();
		refreshSummary();
	} else {
		summaryTimer_.stop();
	}
}

void BluFoxApi::refreshSummary()
{
	if (!isSignedIn())
		return;
	get("channel", [this](int status, const QByteArray &data) {
		if (handleAuthFailure(status))
			return;
		if (status != 200)
			return; // keep the last data; the dock shows it as it is
		const QJsonObject o = parseObject(data);
		ChannelSummary s;
		s.valid = true;
		const QJsonObject channel = o["channel"].toObject();
		s.displayName = channel["displayName"].toString().left(64);
		if (s.displayName.isEmpty())
			s.displayName = channel["login"].toString().left(64);
		s.live = o["live"].toBool();
		s.startedAt = parseTime(o["startedAt"]);
		s.title = o["title"].toString().left(140);
		s.viewers = nullableInt(o["viewers"]);
		s.chatPerMinute = nullableInt(o["chatPerMinute"]);
		s.nextAdAt = parseTime(o["nextAdAt"]);
		s.momentsToday = nullableInt(o["momentsToday"]);
		if (o["lastRaid"].isObject()) {
			const QJsonObject r = o["lastRaid"].toObject();
			RaidInfo raid;
			raid.from = r["from"].isString() ? r["from"].toString().left(64) : QString();
			raid.viewers = qMax(0, r["viewers"].toInt());
			raid.at = parseTime(r["at"]);
			s.lastRaid = raid;
		}
		if (o["category"].isObject()) {
			const QJsonObject c = o["category"].toObject();
			s.categoryId = c["id"].toString().left(40);
			s.categoryName = c["name"].toString().left(140);
			const QString art = c["boxArtUrl"].toString();
			// Checked with the size filled in: only Twitch's CDN over https.
			if (art.size() <= 1024 &&
			    isAllowedHttpsUrl(boxArtUrl(art.toStdString(), 72, 96), imageAllowlist()))
				s.boxArtUrl = art;
		}
		for (const QJsonValue &t : o["tags"].toArray()) {
			if (s.tags.size() >= 10)
				break;
			const QString tag = t.toString().left(25);
			if (!tag.isEmpty())
				s.tags << tag;
		}
		const QJsonObject can = o["can"].toObject();
		s.canTitle = can["title"].toBool();
		s.canClip = can["clip"].toBool();
		s.canMarker = can["marker"].toBool();
		// The picture is loaded only from the image allowlist (Twitch's CDN).
		const QString picture = channel["profileImageUrl"].toString();
		if (picture.size() <= 1024 && isAllowedHttpsUrl(picture.toStdString(), imageAllowlist()))
			s.profileImageUrl = picture;
		summary_ = s;
		emit summaryUpdated();
		loadAvatar(s.profileImageUrl);
	});
}

void BluFoxApi::loadAvatar(const QString &url)
{
	if (url == avatarUrl_)
		return;
	avatarUrl_ = url;
	if (!avatar_.isNull()) {
		avatar_ = QImage();
		emit avatarUpdated();
	}
	if (url.isEmpty())
		return; // no picture: the dock shows the first letter of the name
	HttpRequest req;
	req.url = url.toStdString();
	req.accept = "image/png, image/jpeg";
	req.allowlist = imageAllowlist();
	req.maxBytes = kMaxAvatarBytes;
	// No bearerToken: the BluFox token never goes to the image host (and the
	// HTTP client would refuse it).
	HttpClient::instance().send(std::move(req), this, [this, url](const HttpResponse &r) {
		if (url != avatarUrl_ || r.status != 200)
			return;
		const QImage image = decodeImage(r);
		if (image.isNull())
			return;
		avatar_ = image;
		emit avatarUpdated();
	});
}

// ---------------------------------------------------------------------------
// The dock's chat. Read only, and shown in the dock only: it is never made
// into an OBS source and never added to a scene or an output, because Twitch's
// Terms of Service forbid merged chat of other platforms on the Twitch stream.

void BluFoxApi::setChatState(ChatState state)
{
	chatState_ = state;
}

void BluFoxApi::setChatActive(bool active)
{
	chatActive_ = active;
	if (!active || !isSignedIn()) {
		chatTimer_.stop();
		if (chatState_ != ChatState::NeedsReconnect && chatState_ != ChatState::NotAllowed)
			setChatState(ChatState::Off);
		emit chatUpdated();
		return;
	}
	if (chatState_ == ChatState::Off) {
		setChatState(ChatState::Loading);
		emit chatUpdated();
	}
	if (!chatInFlight_ && !chatTimer_.isActive())
		pollChat();
}

void BluFoxApi::scheduleChat(int serverHintMs)
{
	if (chatActive_ && isSignedIn())
		chatTimer_.start(chatPollDelayMs(serverHintMs, chatFailures_));
}

void BluFoxApi::pollChat()
{
	if (!chatActive_ || !isSignedIn() || chatInFlight_)
		return;
	chatInFlight_ = true;
	std::string path = "chat";
	if (isValidChatCursor(chatCursor_.toStdString()))
		path += "?after=" + chatCursor_.toStdString();
	HttpRequest req;
	req.url = endpoint(path.c_str());
	req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	req.maxBytes = 512 * 1024;
	HttpClient::instance().send(std::move(req), this, [this](const HttpResponse &r) {
		chatInFlight_ = false;
		if (handleAuthFailure(r.status))
			return;
		const QJsonObject o = parseObject(QByteArray::fromStdString(r.body));
		if (r.status == 403) {
			// insufficient_scope: connected before the chat existed. Any other
			// 403: the person's role doesn't allow it (now). Asked again slowly.
			setChatState(o["error"].toString() == QLatin1String("insufficient_scope")
					     ? ChatState::NeedsReconnect
					     : ChatState::NotAllowed);
			chat_.clear();
			emit chatUpdated();
			chatFailures_ = 0;
			scheduleChat(60000);
			return;
		}
		if (r.status != 200 || !o["lines"].isArray()) {
			++chatFailures_;
			setChatState(ChatState::Unreachable);
			emit chatUpdated();
			scheduleChat(r.retryAfterSeconds > 0 ? r.retryAfterSeconds * 1000 : 3000);
			return;
		}
		chatFailures_ = 0;
		std::vector<ChatLine> lines;
		const QJsonArray array = o["lines"].toArray();
		for (int i = 0; i < array.size() && i < static_cast<int>(kChatMaxLines); ++i) {
			const QJsonObject l = array[i].toObject();
			ChatLine line;
			if (!parseChatPlatform(l["platform"].toString().toStdString(), line.platform))
				continue;
			line.id = l["id"].toString().toStdString();
			if (line.id.empty() || line.id.size() > kChatMaxIdBytes)
				continue;
			line.at = static_cast<long long>(l["at"].toDouble());
			line.name = cutUtf8(l["name"].toString().toStdString(), kChatMaxNameBytes);
			line.text = cutUtf8(l["text"].toString().toStdString(), kChatMaxTextBytes);
			if (line.text.empty())
				continue;
			const std::string color = l["color"].toString().toStdString();
			line.color = isHexColor(color) ? color : std::string();
			line.bot = l["bot"].toBool();
			lines.push_back(std::move(line));
		}
		std::vector<ChatRemoval> removed;
		const QJsonArray gone = o["removed"].toArray();
		for (int i = 0; i < gone.size() && i < 2 * static_cast<int>(kChatMaxLines); ++i) {
			const QJsonObject g = gone[i].toObject();
			ChatRemoval rm;
			if (!parseChatPlatform(g["platform"].toString().toStdString(), rm.platform))
				continue;
			rm.id = g["id"].toString().toStdString();
			if (!rm.id.empty() && rm.id.size() <= kChatMaxIdBytes)
				removed.push_back(std::move(rm));
		}
		const QString cursor = o["cursor"].toString();
		if (isValidChatCursor(cursor.toStdString()))
			chatCursor_ = cursor;
		chatBotOn_ = o["chatOn"].toBool(true);
		youtubeChat_ = o["platforms"].toObject()["youtube"].toBool();
		chat_.apply(lines, removed);
		setChatState(ChatState::Ok);
		emit chatUpdated();
		scheduleChat(o["pollMs"].toInt(15000));
	});
}

QString BluFoxApi::errorKeyFor(int status, const QByteArray &body)
{
	const QJsonObject o = parseObject(body);
	const QString code = o["code"].toString();
	if (status == 409 && code == QLatin1String("not_live"))
		return QStringLiteral("Dock.NeedsLive");
	if (status == 409 && code == QLatin1String("no_alerts"))
		return QStringLiteral("Dock.Error.NoAlerts");
	if (status == 409 && code == QLatin1String("chat_connect"))
		return QStringLiteral("Dock.Error.ChatConnect");
	if (status == 409 && code == QLatin1String("missing_scope"))
		return QStringLiteral("Dock.Error.MissingScope");
	if (needsReconnect(status, body))
		return QStringLiteral("Dock.Error.Reconnect");
	if (status == 403 && code == QLatin1String("live_locked"))
		return QStringLiteral("Dock.Error.LiveLocked");
	if ((status == 409 && code == QLatin1String("twitch")) || status == 502)
		return QStringLiteral("Dock.Error.Twitch");
	if (status == 409)
		return QStringLiteral("Dock.Error.TwitchSetup");
	if (status == 403)
		return QStringLiteral("Dock.Error.NotAllowed");
	if (status == 429)
		return QStringLiteral("Dock.Error.TooFast");
	return QStringLiteral("Dock.Action.Failed");
}

bool BluFoxApi::needsReconnect(int status, const QByteArray &body)
{
	return status == 403 && parseObject(body)["error"].toString() == QLatin1String("insufficient_scope");
}

void BluFoxApi::call(const char *method, const QString &path, const QByteArray &json, QObject *context,
		     std::function<void(int, const QByteArray &)> done)
{
	if (!isSignedIn()) {
		done(401, QByteArray());
		return;
	}
	HttpRequest req;
	req.method = method;
	req.url = endpoint(path.toUtf8().constData());
	req.body = json.toStdString();
	req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	QPointer<QObject> guard(context);
	HttpClient::instance().send(std::move(req), this, [this, guard, done](const HttpResponse &r) {
		if (handleAuthFailure(r.status)) {
			if (guard)
				done(401, QByteArray());
			return;
		}
		if (guard)
			done(r.status, QByteArray::fromStdString(r.body));
	});
}

void BluFoxApi::loadImage(const QString &url, QObject *context, std::function<void(const QImage &)> done)
{
	if (!isAllowedHttpsUrl(url.toStdString(), imageAllowlist())) {
		done(QImage());
		return;
	}
	HttpRequest req;
	req.url = url.toStdString();
	req.accept = "image/png, image/jpeg";
	req.allowlist = imageAllowlist();
	req.maxBytes = kMaxAvatarBytes;
	// No bearerToken: the BluFox token never goes to the image host.
	QPointer<QObject> guard(context);
	HttpClient::instance().send(std::move(req), this, [guard, done](const HttpResponse &r) {
		if (!guard)
			return;
		done(r.status == 200 ? decodeImage(r) : QImage());
	});
}

void BluFoxApi::setTitle(const QString &title)
{
	if (!isSignedIn())
		return;
	QJsonObject body;
	body["title"] = title.left(140);
	post("channel/title", QJsonDocument(body).toJson(QJsonDocument::Compact),
	     [this](int status, const QByteArray &data) {
		     if (handleAuthFailure(status))
			     return;
		     const bool ok = status == 200;
		     emit actionFinished("title", ok,
					 ok ? QStringLiteral("Dock.Title.Done") : errorKeyFor(status, data));
		     if (ok)
			     refreshSummary();
	     });
}

void BluFoxApi::reportLive()
{
	if (!isSignedIn())
		return;
	// Only the state. Platforms, servers, keys and output settings are never sent.
	post("stream", QByteArray(R"({"state":"live"})"), [this](int status, const QByteArray &) {
		if (handleAuthFailure(status))
			return;
		refreshSummary();
	});
}

void BluFoxApi::reportEnd()
{
	if (!isSignedIn())
		return;
	post("stream", QByteArray(R"({"state":"ended"})"), [this](int status, const QByteArray &) {
		if (handleAuthFailure(status))
			return;
		refreshSummary();
	});
}

void BluFoxApi::createClip()
{
	if (!isSignedIn())
		return;
	post("clip", QByteArray(), [this](int status, const QByteArray &data) {
		if (handleAuthFailure(status))
			return;
		const bool ok = status == 200;
		emit actionFinished("clip", ok, ok ? QStringLiteral("Dock.Clip.Done") : errorKeyFor(status, data));
	});
}

void BluFoxApi::addMarker()
{
	if (!isSignedIn())
		return;
	post("marker", QByteArray("{}"), [this](int status, const QByteArray &data) {
		if (handleAuthFailure(status))
			return;
		const bool ok = status == 200;
		if (ok) {
			const QJsonValue pos = parseObject(data)["positionSeconds"];
			emit markerAdded(pos.isDouble() ? qMax(0, pos.toInt()) : -1);
		}
		emit actionFinished("marker", ok, ok ? QStringLiteral("Dock.Marker.Done") : errorKeyFor(status, data));
	});
}

void BluFoxApi::fetchLayout(QObject *context, std::function<void(int, const QByteArray &)> done)
{
	if (!isSignedIn()) {
		done(401, QByteArray());
		return;
	}
	HttpRequest req;
	req.url = endpoint("layout");
	req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	req.maxBytes = 256 * 1024;
	QPointer<QObject> guard(context);
	HttpClient::instance().send(std::move(req), this, [this, guard, done](const HttpResponse &r) {
		// A rejected token still answers the caller: it waits for this.
		handleAuthFailure(r.status);
		if (!guard)
			return;
		done(r.status, QByteArray::fromStdString(r.body));
	});
}

void BluFoxApi::speedtestPost(const std::string &path, QObject *context,
			      std::function<void(int status, const QByteArray &body)> done)
{
	if (!isSignedIn()) {
		done(401, QByteArray());
		return;
	}
	HttpRequest req;
	req.method = "POST";
	req.url = endpoint(("speedtest/" + path).c_str());
	req.bearerToken = token_;
	req.allowlist = blufoxAllowlist();
	req.maxBytes = 64 * 1024;
	QPointer<QObject> guard(context);
	HttpClient::instance().send(std::move(req), this, [this, guard, done](const HttpResponse &r) {
		handleAuthFailure(r.status);
		if (!guard)
			return;
		done(r.status, QByteArray::fromStdString(r.body));
	});
}

std::string BluFoxApi::speedtestChunkUrl(const std::string &testId) const
{
	return endpoint(("speedtest/" + testId + "/chunk?step=").c_str());
}

void BluFoxApi::shutdown()
{
	cancelDeviceLogin();
	summaryTimer_.stop();
	chatTimer_.stop();
	secrets::wipe(token_);
}

} // namespace blufox
