// SPDX-License-Identifier: GPL-2.0-or-later
#include "live_service.hpp"
#include "blufox_api.hpp"

#include "../core/sha256.hpp"

#include <obs-module.h>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace blufox {

namespace {

constexpr int kFastPollMs = 2000;  // 30 a minute; the route allows 60
constexpr int kSlowPollMs = 15000; // behind other tabs, for the count on Activity
constexpr int kMaxEntries = 60;

std::string str(const QJsonValue &v, int max)
{
	return v.isString() ? v.toString().left(max).toStdString() : std::string();
}

int intOr(const QJsonValue &v, int fallback = -1)
{
	return v.isDouble() ? v.toInt() : fallback;
}

int64_t msOr(const QJsonValue &v)
{
	return v.isDouble() ? static_cast<int64_t>(v.toDouble()) : 0;
}

bool validId(const QString &id)
{
	if (id.isEmpty() || id.size() > 40)
		return false;
	for (const QChar c : id)
		if (!(c.isLetterOrNumber() && c.unicode() < 128) && c != QLatin1Char('-') && c != QLatin1Char('_'))
			return false;
	return true;
}

QueueEntry parseEntry(const QJsonObject &o)
{
	QueueEntry e;
	e.qid = str(o["qid"], 40);
	e.eventId = str(o["eventId"], 120);
	e.kind = parseAlertKind(str(o["kind"], 16));
	e.platform = parseAlertPlatform(str(o["platform"], 16));
	const QJsonObject user = o["user"].toObject();
	e.userLogin = str(user["login"], 64);
	e.userName = str(user["name"], 64);
	if (e.userName.empty())
		e.userName = e.userLogin;
	e.label = str(o["label"], 200);
	const QJsonObject d = o["detail"].toObject();
	e.tier = str(d["tier"], 16);
	e.months = intOr(d["months"]);
	e.viewers = intOr(d["viewers"]);
	e.bits = intOr(d["bits"]);
	e.amount = intOr(d["amount"]);
	e.amountText = str(d["amountText"], 32);
	e.reward = str(d["reward"], 64);
	e.game = str(d["game"], 140);
	e.message = str(o["message"], 300);
	e.durationMs = msOr(o["durationMs"]);
	e.enqueuedAt = msOr(o["enqueuedAt"]);
	e.startedAt = msOr(o["startedAt"]);
	e.endedAt = msOr(o["endedAt"]);
	e.etaMs = o["etaMs"].isDouble() ? static_cast<int64_t>(o["etaMs"].toDouble()) : -1;
	e.test = o["test"].toBool();
	e.replay = o["replay"].toBool();
	return e;
}

std::vector<QueueEntry> parseEntries(const QJsonValue &v)
{
	std::vector<QueueEntry> out;
	for (const QJsonValue &item : v.toArray()) {
		if (int(out.size()) >= kMaxEntries)
			break;
		if (item.isObject())
			out.push_back(parseEntry(item.toObject()));
	}
	return out;
}

} // namespace

LiveService &LiveService::instance()
{
	static LiveService *service = new LiveService();
	return *service;
}

LiveService::LiveService()
{
	pollTimer_.setSingleShot(true);
	connect(&pollTimer_, &QTimer::timeout, this, &LiveService::refreshQueue);
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		queue_ = QueueView();
		access_ = QueueAccess::Unknown;
		failures_ = 0;
		emit queueChanged();
		if (signedIn)
			schedule();
	});
}

bool LiveService::supports(LiveFeature f) const
{
	switch (f) {
	case LiveFeature::AlertQueue:
	case LiveFeature::Ads:
	case LiveFeature::ShoutOut:
	case LiveFeature::Thank:
		// BluFox's alert queue routes (docs/API.md). Not where this
		// connection can't read the queue.
		return BluFoxApi::instance().liveAvailable() && access_ != QueueAccess::NeedsReconnect &&
		       access_ != QueueAccess::NotAllowed;
	case LiveFeature::StreamInfo:
	case LiveFeature::FollowersOnly:
	case LiveFeature::ChatSend:
	case LiveFeature::PostHighlights:
	case LiveFeature::Polls:
		// Asked for in BluFox's contract ("Requests from OBS plugin"); no
		// route yet, so the dock doesn't offer them.
		return false;
	}
	return false;
}

bool LiveService::canRun(QuickAction a) const
{
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	switch (a) {
	case QuickAction::Brb:
	case QuickAction::MuteMic:
	case QuickAction::SaveReplay:
	case QuickAction::HideChatOverlay:
	case QuickAction::StartRecording:
		return true; // OBS's own
	case QuickAction::Marker:
		return api.isSignedIn() && s.valid && s.canMarker;
	case QuickAction::Clip:
		return api.isSignedIn() && s.valid && s.canClip;
	case QuickAction::RunAd:
		return supports(LiveFeature::Ads);
	case QuickAction::PauseAlerts:
	case QuickAction::ReplayAlert:
	case QuickAction::TestAlert:
		return supports(LiveFeature::AlertQueue);
	case QuickAction::ShoutOut:
		return supports(LiveFeature::ShoutOut);
	case QuickAction::StartPoll:
	case QuickAction::Giveaway:
	case QuickAction::ShieldMode:
	case QuickAction::EmoteOnly:
	case QuickAction::Prediction:
	case QuickAction::SkipSong:
	case QuickAction::Raid:
	case QuickAction::GoalPlusOne:
		return supports(LiveFeature::Polls);
	}
	return false;
}

void LiveService::setQueueWanted(bool wanted, bool fast)
{
	const bool changed = wanted != wanted_ || fast != fast_;
	wanted_ = wanted;
	fast_ = fast;
	if (!wanted) {
		pollTimer_.stop();
		return;
	}
	if (changed)
		schedule();
}

void LiveService::schedule()
{
	if (!wanted_ || !BluFoxApi::instance().liveAvailable() || access_ == QueueAccess::NeedsReconnect ||
	    access_ == QueueAccess::NotAllowed)
		return;
	if (inFlight_)
		return;
	// Slower after errors, up to a minute.
	const int base = fast_ ? kFastPollMs : kSlowPollMs;
	const int wait = failures_ == 0 ? base : qMin(60000, base * (1 << qMin(failures_, 5)));
	if (!pollTimer_.isActive() || pollTimer_.remainingTime() > wait)
		pollTimer_.start(queue_.valid ? wait : 0);
}

void LiveService::refreshQueue()
{
	BluFoxApi &api = BluFoxApi::instance();
	if (!api.liveAvailable() || inFlight_)
		return;
	inFlight_ = true;
	api.call("GET", QStringLiteral("alerts/queue"), QByteArray(), this, [this](int status, const QByteArray &body) {
		inFlight_ = false;
		if (status == 200) {
			failures_ = 0;
			access_ = QueueAccess::Ok;
			applyQueue(body);
		} else if (BluFoxApi::needsReconnect(status, body)) {
			access_ = QueueAccess::NeedsReconnect;
			emit queueChanged();
			return;
		} else if (status == 403) {
			access_ = QueueAccess::NotAllowed;
			emit queueChanged();
			return;
		} else if (status == 401) {
			return;
		} else {
			// 404 (an older BluFox), network trouble, 429, 5xx: try again later.
			++failures_;
			if (status == 404)
				access_ = QueueAccess::Unknown;
		}
		schedule();
	});
}

void LiveService::applyQueue(const QByteArray &body)
{
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	if (!doc.isObject())
		return;
	const QJsonObject o = doc.object();
	QueueView v;
	v.valid = true;
	v.rev = msOr(o["rev"]);
	v.serverNow = msOr(o["serverNow"]);
	v.receivedAt = QDateTime::currentMSecsSinceEpoch();
	v.paused = o["paused"].toBool();
	v.brb = o["brb"].toBool();
	v.obsOpen = qMax(0, intOr(o["obsOpen"], 0));
	if (o["now"].isObject())
		v.now = parseEntry(o["now"].toObject());
	v.next = parseEntries(o["next"]);
	v.waiting = qMax(int(v.next.size()), intOr(o["waiting"], 0));
	v.played = parseEntries(o["played"]);
	if (v.serverNow <= 0)
		v.serverNow = v.receivedAt;
	queue_ = v;
	emit queueChanged();
}

void LiveService::control(const char *method, const QString &path, const QByteArray &json, const QString &action,
			  const QString &okKey)
{
	BluFoxApi::instance().call(method, path, json, this, [this, action, okKey](int status, const QByteArray &body) {
		if (status == 401)
			return;
		const bool ok = status == 200;
		if (ok) {
			const QJsonObject o = QJsonDocument::fromJson(body).object();
			// Queue routes answer with the new queue.
			if (o.contains(QStringLiteral("rev")))
				applyQueue(body);
			if (action == QLatin1String("brb"))
				emit brbChanged(o["brb"].toBool());
			if (action == QLatin1String("pause") || action == QLatin1String("brb"))
				refreshQueue();
		} else if (BluFoxApi::needsReconnect(status, body)) {
			access_ = QueueAccess::NeedsReconnect;
			emit queueChanged();
		}
		emit actionFinished(action, ok, ok ? okKey : BluFoxApi::errorKeyFor(status, body));
	});
}

void LiveService::skip(const QString &qid)
{
	QJsonObject body;
	if (validId(qid))
		body["qid"] = qid;
	control("POST", QStringLiteral("alerts/skip"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("skip"), QStringLiteral("Activity.Skipped"));
}

void LiveService::setAlertsPaused(bool paused)
{
	QJsonObject body;
	body["paused"] = paused;
	control("PUT", QStringLiteral("alerts/pause"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("pause"),
		paused ? QStringLiteral("Activity.Paused") : QStringLiteral("Activity.Resumed"));
}

void LiveService::replay(const QString &qid)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	control("POST", QStringLiteral("alerts/replay"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("replay"), QStringLiteral("Activity.Replayed"));
}

void LiveService::testAlert(const QString &kind)
{
	QJsonObject body;
	body["kind"] = kind;
	control("POST", QStringLiteral("alerts/test"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("test"), QStringLiteral("Activity.TestQueued"));
}

void LiveService::setBrb(bool on)
{
	QJsonObject body;
	body["on"] = on;
	control("POST", QStringLiteral("alerts/brb"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("brb"), on ? QStringLiteral("Action.Brb.On") : QStringLiteral("Action.Brb.Off"));
}

void LiveService::runAd(int lengthSeconds)
{
	QJsonObject body;
	body["length"] = clampAdLength(lengthSeconds);
	control("POST", QStringLiteral("ads/commercial"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("ad"), QStringLiteral("Action.RunAd.Done"));
}

void LiveService::shoutOut(const QString &qid)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	control("POST", QStringLiteral("shoutout"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("shoutout"), QStringLiteral("Activity.ShoutedOut"));
}

void LiveService::thank(const QString &qid, const QString &text)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	if (!text.trimmed().isEmpty())
		body["text"] = text.trimmed().left(300);
	control("POST", QStringLiteral("chat/thank"), QJsonDocument(body).toJson(QJsonDocument::Compact),
		QStringLiteral("thank"), QStringLiteral("Activity.Thanked"));
}

void LiveService::searchCategories(const QString &, QObject *,
				   std::function<void(const QVector<CategoryResult> &)> done)
{
	// No category search route in BluFox's OBS API yet ("Requests from OBS
	// plugin" in the contract). The editor only offers search when supported.
	if (done)
		done({});
}

void LiveService::updateStreamInfo(const StreamInfoUpdate &update)
{
	// Until BluFox has a route for title, category and tags on every
	// platform, the title goes to Twitch through the route that exists.
	if (!update.title.trimmed().isEmpty())
		BluFoxApi::instance().setTitle(update.title.trimmed());
}

QString LiveService::cachePath(const QString &url) const
{
	Sha256 h;
	h.update(url.toStdString());
	char *dir = obs_module_config_path("boxart");
	const QString path = dir ? QString::fromUtf8(dir) : QString();
	bfree(dir);
	if (path.isEmpty())
		return QString();
	return path + QLatin1Char('/') + QString::fromStdString(h.hexDigest()).left(32) + QStringLiteral(".png");
}

QImage LiveService::boxArt(const QString &templ)
{
	if (templ.isEmpty())
		return QImage();
	const QString url = QString::fromStdString(boxArtUrl(templ.toStdString(), 72, 96));
	auto it = boxArt_.find(url);
	if (it != boxArt_.end())
		return it.value();
	if (boxArtLoading_.contains(url))
		return QImage();
	const QString file = cachePath(url);
	if (!file.isEmpty() && QFileInfo::exists(file)) {
		QImage cached(file);
		if (!cached.isNull() && cached.width() <= 1024 && cached.height() <= 1024) {
			boxArt_.insert(url, cached);
			return cached;
		}
	}
	boxArtLoading_.insert(url);
	BluFoxApi::instance().loadImage(url, this, [this, url, templ, file](const QImage &image) {
		boxArtLoading_.remove(url);
		if (image.isNull())
			return;
		boxArt_.insert(url, image);
		if (!file.isEmpty()) {
			QDir().mkpath(QFileInfo(file).absolutePath());
			image.save(file, "PNG");
		}
		emit boxArtLoaded(templ);
	});
	return QImage();
}

void LiveService::shutdown()
{
	pollTimer_.stop();
	wanted_ = false;
}

} // namespace blufox
