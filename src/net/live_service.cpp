// SPDX-License-Identifier: GPL-2.0-or-later
#include "live_service.hpp"
#include "blufox_api.hpp"

#include "../core/sha256.hpp"
#include "../scenes/layout.hpp"

#include <obs-module.h>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace blufox {

namespace {

constexpr int kFastPollMs = 2000;       // 30 a minute; the route allows 60
constexpr int kSlowPollMs = 15000;      // behind other tabs, for the count on Activity
constexpr int kEngagePollMs = 10000;    // polls and giveaway: 6 a minute each; the routes allow 60
constexpr qint64 kRaidWindowMs = 90000; // Twitch sends the raid after 90 seconds

bool validId(const QString &id)
{
	if (id.isEmpty() || id.size() > 40)
		return false;
	for (const QChar c : id)
		if (!(c.isLetterOrNumber() && c.unicode() < 128) && c != QLatin1Char('-') && c != QLatin1Char('_'))
			return false;
	return true;
}

QByteArray json(const QJsonObject &o)
{
	return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

} // namespace

LiveService &LiveService::instance()
{
	static LiveService *service = new LiveService();
	return *service;
}

LiveService::LiveService()
{
	// BluFox has no connection that may change a YouTube broadcast or a Kick
	// stream: those answer not_supported until BluFox says otherwise.
	infoResults_.insert(QStringLiteral("youtube"), QStringLiteral("not_supported"));
	infoResults_.insert(QStringLiteral("kick"), QStringLiteral("not_supported"));
	pollTimer_.setSingleShot(true);
	connect(&pollTimer_, &QTimer::timeout, this, &LiveService::refreshQueue);
	engageTimer_.setInterval(kEngagePollMs);
	connect(&engageTimer_, &QTimer::timeout, this, &LiveService::refreshEngage);
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		queue_ = QueueView();
		access_ = QueueAccess::Unknown;
		failures_ = 0;
		chatModes_ = ChatModes();
		polls_ = PollsState();
		giveaway_ = GiveawayState();
		shield_.reset();
		raidPendingUntil_ = 0;
		recap_ = ServerRecap();
		goals_.clear();
		goalsAsked_ = false;
		emit queueChanged();
		emit chatModesChanged();
		emit engageChanged();
		emit recapChanged();
		if (signedIn)
			schedule();
	});
	// The summary arrives after signing in: start what waited for it.
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, [this] {
		schedule();
		if ((engageWanted_ || chatModesWanted_) && !engageTimer_.isActive() &&
		    BluFoxApi::instance().liveAvailable()) {
			engageTimer_.start();
			refreshEngage();
		}
	});
}

bool LiveService::supports(LiveFeature f) const
{
	const bool live = BluFoxApi::instance().liveAvailable();
	switch (f) {
	case LiveFeature::AlertQueue:
	case LiveFeature::Ads:
	case LiveFeature::ShoutOut:
	case LiveFeature::Thank:
		// BluFox's alert queue routes (docs/API.md). Not where this
		// connection can't read the queue.
		return live && access_ != QueueAccess::NeedsReconnect && access_ != QueueAccess::NotAllowed;
	case LiveFeature::StreamInfo:
	case LiveFeature::ChatModes:
	case LiveFeature::ChatSend:
	case LiveFeature::ChatModerate:
	case LiveFeature::PostHighlights:
	case LiveFeature::Recap:
	case LiveFeature::Polls:
	case LiveFeature::Predictions:
	case LiveFeature::Giveaway:
	case LiveFeature::Shield:
	case LiveFeature::Raid:
	case LiveFeature::Goal:
		// BluFox's dock routes (docs/API.md, "Dock routes"). A connection
		// older than their scopes hears "Connect BluFox again" when it uses
		// one, not before.
		return live;
	case LiveFeature::Songs:
		// Song requests are switched off on BluFox for now; once it says so,
		// Skip song is not offered.
		return live && !songsOff_;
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
		return supports(LiveFeature::Polls);
	case QuickAction::Prediction:
		return supports(LiveFeature::Predictions);
	case QuickAction::Giveaway:
		return supports(LiveFeature::Giveaway);
	case QuickAction::ShieldMode:
		return supports(LiveFeature::Shield);
	case QuickAction::EmoteOnly:
		return supports(LiveFeature::ChatModes);
	case QuickAction::SkipSong:
		return supports(LiveFeature::Songs);
	case QuickAction::Raid:
		return supports(LiveFeature::Raid);
	case QuickAction::GoalPlusOne:
		return supports(LiveFeature::Goal);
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
	QueueView v;
	if (!parseQueueView(body, QDateTime::currentMSecsSinceEpoch(), v))
		return;
	queue_ = v;
	emit queueChanged();
}

QString LiveService::errorKey(const QString &action, int status, const QByteArray &body)
{
	const QString code = routeErrorCode(body);
	// Answers only some routes give, in plain language.
	if (status == 409 && code == QLatin1String("songs_off")) {
		songsOff_ = true;
		emit engageChanged();
		return QStringLiteral("Action.SkipSong.Off");
	}
	if (status == 409 && code == QLatin1String("nothing_playing"))
		return QStringLiteral("Action.SkipSong.Nothing");
	if (action == QLatin1String("chatmodes") && status == 409 && code == QLatin1String("missing_scope"))
		return QStringLiteral("ChatModes.MissingScope");
	if (action == QLatin1String("moderate") || action == QLatin1String("send")) {
		if (code == QLatin1String("chat_off"))
			return QStringLiteral("ChatWindow.ChatOff");
		if (code == QLatin1String("self"))
			return QStringLiteral("ChatWindow.Self");
		if (status == 404 && code == QLatin1String("not_found"))
			return QStringLiteral("ChatWindow.Gone");
		if (code == QLatin1String("not_supported"))
			return QStringLiteral("ChatWindow.YouTube");
		if (code == QLatin1String("dropped"))
			return QStringLiteral("ChatWindow.Dropped");
	}
	if (action == QLatin1String("highlights")) {
		if (code == QLatin1String("no_discord"))
			return QStringLiteral("Highlights.NoDiscord");
		if (code == QLatin1String("no_channel"))
			return QStringLiteral("Highlights.NoChannel");
		if (code == QLatin1String("discord"))
			return QStringLiteral("Highlights.Discord");
	}
	if (code == QLatin1String("poll_active"))
		return QStringLiteral("Action.Poll.Running");
	if (code == QLatin1String("prediction_active"))
		return QStringLiteral("Action.Prediction.Running");
	if (code == QLatin1String("not_affiliate"))
		return QStringLiteral("Action.NotAffiliate");
	if (action == QLatin1String("giveaway") && code == QLatin1String("running"))
		return QStringLiteral("Action.Giveaway.Running");
	if (action == QLatin1String("giveaway") && code == QLatin1String("off"))
		return QStringLiteral("Action.Giveaway.Off");
	if (action == QLatin1String("goal") && status == 404)
		return QStringLiteral("Action.Goal.Gone");
	return BluFoxApi::errorKeyFor(status, body);
}

void LiveService::control(const char *method, const QString &path, const QByteArray &body, const QString &action,
			  const QString &okKey, std::function<QString(const QByteArray &)> onOk)
{
	const bool queueRoute = path.startsWith(QLatin1String("alerts/"));
	BluFoxApi::instance().call(method, path, body, this,
				   [this, action, okKey, onOk, queueRoute](int status, const QByteArray &answer) {
					   if (status == 401)
						   return;
					   // 202: handed to BluFox's worker (giveaway, moderation).
					   const bool ok = status == 200 || status == 202;
					   QString key = okKey;
					   if (ok) {
						   const QJsonObject o = QJsonDocument::fromJson(answer).object();
						   // Queue routes answer with the new queue.
						   if (o.contains(QStringLiteral("rev")))
							   applyQueue(answer);
						   if (action == QLatin1String("brb"))
							   emit brbChanged(o["brb"].toBool());
						   if (action == QLatin1String("pause") ||
						       action == QLatin1String("brb"))
							   refreshQueue();
						   if (onOk) {
							   const QString other = onOk(answer);
							   if (!other.isEmpty())
								   key = other;
						   }
					   } else if (queueRoute && BluFoxApi::needsReconnect(status, answer)) {
						   // Only the queue's own routes stop the queue: a
						   // connection older than another route's scope
						   // hears "Connect BluFox again" for that action only.
						   access_ = QueueAccess::NeedsReconnect;
						   emit queueChanged();
					   }
					   emit actionFinished(action, ok, ok ? key : errorKey(action, status, answer));
				   });
}

void LiveService::skip(const QString &qid)
{
	QJsonObject body;
	if (validId(qid))
		body["qid"] = qid;
	control("POST", QStringLiteral("alerts/skip"), json(body), QStringLiteral("skip"),
		QStringLiteral("Activity.Skipped"));
}

void LiveService::setAlertsPaused(bool paused)
{
	QJsonObject body;
	body["paused"] = paused;
	control("PUT", QStringLiteral("alerts/pause"), json(body), QStringLiteral("pause"),
		paused ? QStringLiteral("Activity.Paused") : QStringLiteral("Activity.Resumed"));
}

void LiveService::replay(const QString &qid)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	control("POST", QStringLiteral("alerts/replay"), json(body), QStringLiteral("replay"),
		QStringLiteral("Activity.Replayed"));
}

void LiveService::testAlert(const QString &kind)
{
	QJsonObject body;
	body["kind"] = kind;
	control("POST", QStringLiteral("alerts/test"), json(body), QStringLiteral("test"),
		QStringLiteral("Activity.TestQueued"));
}

void LiveService::setBrb(bool on)
{
	QJsonObject body;
	body["on"] = on;
	control("POST", QStringLiteral("alerts/brb"), json(body), QStringLiteral("brb"),
		on ? QStringLiteral("Action.Brb.On") : QStringLiteral("Action.Brb.Off"));
}

void LiveService::runAd(int lengthSeconds)
{
	QJsonObject body;
	body["length"] = clampAdLength(lengthSeconds);
	control("POST", QStringLiteral("ads/commercial"), json(body), QStringLiteral("ad"),
		QStringLiteral("Action.RunAd.Done"));
}

void LiveService::shoutOut(const QString &qid)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	control("POST", QStringLiteral("shoutout"), json(body), QStringLiteral("shoutout"),
		QStringLiteral("Activity.ShoutedOut"));
}

void LiveService::thank(const QString &qid, const QString &text)
{
	if (!validId(qid))
		return;
	QJsonObject body;
	body["qid"] = qid;
	if (!text.trimmed().isEmpty())
		body["text"] = text.trimmed().left(300);
	control("POST", QStringLiteral("chat/thank"), json(body), QStringLiteral("thank"),
		QStringLiteral("Activity.Thanked"));
}

// --- stream info ----------------------------------------------------------------

void LiveService::searchCategories(const QString &query, QObject *context,
				   std::function<void(const QVector<CategoryResult> &)> done)
{
	const QString q = categoryQuery(query);
	if (q.isEmpty() || !supports(LiveFeature::StreamInfo)) {
		if (done)
			done({});
		return;
	}
	BluFoxApi::instance().call("GET", QStringLiteral("categories?q=") + q, QByteArray(), context,
				   [done](int status, const QByteArray &body) {
					   if (done)
						   done(status == 200 ? parseCategories(body)
								      : QVector<CategoryResult>());
				   });
}

void LiveService::updateStreamInfo(const StreamInfoUpdate &update)
{
	const QByteArray body = streamInfoBody(update);
	if (body.isEmpty())
		return;
	const StreamInfoUpdate u = update;
	BluFoxApi::instance().call(
		"POST", QStringLiteral("channel/info"), body, this, [this, u](int status, const QByteArray &answer) {
			if (status == 401)
				return;
			if (status != 200) {
				emit actionFinished(QStringLiteral("streaminfo"), false,
						    errorKey(QStringLiteral("streaminfo"), status, answer));
				return;
			}
			const StreamInfoResult r = parseStreamInfoResult(answer);
			for (auto it = r.results.begin(); it != r.results.end(); ++it)
				infoResults_.insert(it.key(), it.value());
			const QString twitch = r.results.value(QStringLiteral("twitch"));
			const bool ok = twitch == QLatin1String("ok");
			QString key = QStringLiteral("Info.Updated");
			if (!ok && twitch == QLatin1String("missing_scope"))
				key = QStringLiteral("Dock.Error.MissingScope");
			else if (!ok && (twitch == QLatin1String("twitch") || twitch == QLatin1String("rate_limited")))
				key = QStringLiteral("Dock.Error.Twitch");
			else if (!ok)
				key = QStringLiteral("Dock.Error.TwitchSetup");
			emit actionFinished(QStringLiteral("streaminfo"), ok, key);
			// The header shows the new title and category.
			BluFoxApi::instance().refreshSummary();
		});
}

QString LiveService::boxArtFor(const QString &categoryName)
{
	const QString key = categoryName.trimmed().toLower();
	if (key.size() < 2)
		return QString();
	const auto it = artByName_.find(key);
	if (it != artByName_.end())
		return it.value();
	// The channel's own category is known already.
	const ChannelSummary &s = BluFoxApi::instance().summary();
	if (s.categoryName.compare(categoryName, Qt::CaseInsensitive) == 0 && !s.boxArtUrl.isEmpty()) {
		artByName_.insert(key, s.boxArtUrl);
		return s.boxArtUrl;
	}
	artByName_.insert(key, QString());
	const QString name = categoryName.trimmed();
	searchCategories(name, this, [this, key, name](const QVector<CategoryResult> &results) {
		for (const CategoryResult &r : results) {
			if (r.name.compare(name, Qt::CaseInsensitive) == 0 && !r.boxArtUrl.isEmpty()) {
				artByName_.insert(key, r.boxArtUrl);
				emit boxArtFound(name);
				return;
			}
		}
	});
	return QString();
}

// --- chat modes ----------------------------------------------------------------------

void LiveService::refreshChatModes()
{
	if (!supports(LiveFeature::ChatModes) || chatModesInFlight_)
		return;
	chatModesInFlight_ = true;
	BluFoxApi::instance().call("GET", QStringLiteral("chat/settings"), QByteArray(), this,
				   [this](int status, const QByteArray &body) {
					   chatModesInFlight_ = false;
					   const ChatModes m = status == 200 ? parseChatModes(body) : ChatModes();
					   if (m.valid || chatModes_.valid) {
						   chatModes_ = m;
						   emit chatModesChanged();
					   }
				   });
}

void LiveService::setFollowersOnly(bool on)
{
	control("PUT", QStringLiteral("chat/settings"), chatModesBody(on, std::nullopt, std::nullopt),
		QStringLiteral("chatmodes"),
		on ? QStringLiteral("ChatModes.FollowersOn") : QStringLiteral("ChatModes.FollowersOff"),
		[this](const QByteArray &answer) {
			const ChatModes m = parseChatModes(answer);
			if (m.valid) {
				chatModes_ = m;
				emit chatModesChanged();
			}
			return QString();
		});
}

void LiveService::setEmoteOnly(bool on)
{
	control("PUT", QStringLiteral("chat/settings"), chatModesBody(std::nullopt, std::nullopt, on),
		QStringLiteral("chatmodes"),
		on ? QStringLiteral("ChatModes.EmoteOn") : QStringLiteral("ChatModes.EmoteOff"),
		[this](const QByteArray &answer) {
			const ChatModes m = parseChatModes(answer);
			if (m.valid) {
				chatModes_ = m;
				emit chatModesChanged();
			}
			return QString();
		});
}

void LiveService::toggleEmoteOnly()
{
	if (!supports(LiveFeature::ChatModes))
		return;
	// Asked first, so the switch never goes by a guess.
	BluFoxApi::instance().call(
		"GET", QStringLiteral("chat/settings"), QByteArray(), this, [this](int status, const QByteArray &body) {
			if (status == 401)
				return;
			const ChatModes m = status == 200 ? parseChatModes(body) : ChatModes();
			if (!m.valid) {
				emit actionFinished(QStringLiteral("chatmodes"), false,
						    errorKey(QStringLiteral("chatmodes"), status, body));
				return;
			}
			chatModes_ = m;
			emit chatModesChanged();
			setEmoteOnly(!m.emoteOnly);
		});
}

// --- the chat window -----------------------------------------------------------------

void LiveService::sendChat(const QString &text, QObject *context,
			   std::function<void(bool ok, const QString &textKey)> done)
{
	const QByteArray body = chatSendBody(text);
	if (body.isEmpty())
		return;
	BluFoxApi::instance().call(
		"POST", QStringLiteral("chat/send"), body, context, [this, done](int status, const QByteArray &answer) {
			if (status == 401)
				return;
			const bool ok = status == 200;
			if (done)
				done(ok, ok ? QString() : errorKey(QStringLiteral("send"), status, answer));
		});
}

void LiveService::moderate(const QString &messageId, ModAction action)
{
	const QByteArray body = chatModerateBody(QStringLiteral("twitch"), action, messageId);
	if (body.isEmpty())
		return;
	const QString id = messageId;
	const char *okKey = action == ModAction::Delete
				    ? "ChatWindow.Deleting"
				    : (action == ModAction::Timeout ? "ChatWindow.TimingOut" : "ChatWindow.Banning");
	control("POST", QStringLiteral("chat/moderate"), body, QStringLiteral("moderate"), QString::fromLatin1(okKey),
		[this, id, action](const QByteArray &) {
			if (action == ModAction::Delete)
				emit deleteQueued(id);
			return QString();
		});
}

// --- after the stream ------------------------------------------------------------------

void LiveService::postHighlights(const QVector<Highlight> &moments)
{
	const QByteArray body = highlightsBody(moments);
	if (body.isEmpty())
		return;
	control("POST", QStringLiteral("highlights/discord"), body, QStringLiteral("highlights"),
		QStringLiteral("Highlights.Posted"));
}

void LiveService::refreshRecap()
{
	if (!supports(LiveFeature::Recap))
		return;
	BluFoxApi::instance().call("GET", QStringLiteral("stream/recap"), QByteArray(), this,
				   [this](int status, const QByteArray &body) {
					   if (status != 200)
						   return; // 404: no stream measured yet; the dock keeps its own count
					   const ServerRecap r = parseRecap(body);
					   if (!r.valid)
						   return;
					   recap_ = r;
					   emit recapChanged();
				   });
}

// --- polls, predictions, the giveaway --------------------------------------------------

void LiveService::setEngageWanted(bool wanted, bool chatModes)
{
	const bool before = engageWanted_ || chatModesWanted_;
	engageWanted_ = wanted;
	chatModesWanted_ = chatModes;
	const bool any = wanted || chatModes;
	if (!any) {
		engageTimer_.stop();
		return;
	}
	if (!before && BluFoxApi::instance().liveAvailable()) {
		engageTimer_.start();
		refreshEngage();
	}
}

void LiveService::refreshEngage()
{
	BluFoxApi &api = BluFoxApi::instance();
	if (!api.liveAvailable())
		return;
	if (chatModesWanted_)
		refreshChatModes();
	if (!engageWanted_)
		return;
	api.call("GET", QStringLiteral("polls"), QByteArray(), this, [this](int status, const QByteArray &body) {
		if (status == 200) {
			polls_ = parsePollsState(body);
			emit engageChanged();
		}
	});
	api.call("GET", QStringLiteral("giveaway"), QByteArray(), this, [this](int status, const QByteArray &body) {
		if (status == 200) {
			giveaway_ = parseGiveaway(body);
			emit engageChanged();
		}
	});
}

void LiveService::startPoll(const PollSettings &s)
{
	const QByteArray body = pollBody(s);
	if (body.isEmpty())
		return;
	control("POST", QStringLiteral("polls"), body, QStringLiteral("poll"), QStringLiteral("Action.Poll.Started"),
		[this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::endPoll()
{
	if (!polls_.poll || !isTwitchObjectId(polls_.poll->id))
		return;
	QJsonObject body;
	body["action"] = QStringLiteral("end");
	control("PATCH", QStringLiteral("polls/") + polls_.poll->id, json(body), QStringLiteral("poll"),
		QStringLiteral("Action.Poll.Ended"), [this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::startPrediction(const PredictionSettings &s)
{
	const QByteArray body = predictionBody(s);
	if (body.isEmpty())
		return;
	control("POST", QStringLiteral("predictions"), body, QStringLiteral("prediction"),
		QStringLiteral("Action.Prediction.Started"), [this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::lockPrediction()
{
	if (!polls_.prediction || !isTwitchObjectId(polls_.prediction->id))
		return;
	QJsonObject body;
	body["action"] = QStringLiteral("lock");
	control("PATCH", QStringLiteral("predictions/") + polls_.prediction->id, json(body),
		QStringLiteral("prediction"), QStringLiteral("Action.Prediction.Locked"), [this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::resolvePrediction(const QString &outcomeId)
{
	if (!polls_.prediction || !isTwitchObjectId(polls_.prediction->id) || !isTwitchObjectId(outcomeId))
		return;
	QJsonObject body;
	body["action"] = QStringLiteral("resolve");
	body["winningOutcomeId"] = outcomeId;
	control("PATCH", QStringLiteral("predictions/") + polls_.prediction->id, json(body),
		QStringLiteral("prediction"), QStringLiteral("Action.Prediction.Resolved"), [this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::cancelPrediction()
{
	if (!polls_.prediction || !isTwitchObjectId(polls_.prediction->id))
		return;
	QJsonObject body;
	body["action"] = QStringLiteral("cancel");
	control("PATCH", QStringLiteral("predictions/") + polls_.prediction->id, json(body),
		QStringLiteral("prediction"), QStringLiteral("Action.Prediction.Cancelled"),
		[this](const QByteArray &) {
			refreshEngage();
			return QString();
		});
}

void LiveService::startGiveaway(const GiveawaySettings &s)
{
	const QByteArray body = giveawayStartBody(s);
	if (body.isEmpty())
		return;
	// 202: the worker posts in chat; its state follows a moment later.
	control("POST", QStringLiteral("giveaway/start"), body, QStringLiteral("giveaway"),
		QStringLiteral("Action.Giveaway.Started"), [this](const QByteArray &) {
			QTimer::singleShot(2000, this, &LiveService::refreshEngage);
			return QString();
		});
}

void LiveService::drawGiveaway(int count)
{
	QJsonObject body;
	body["count"] = clampGiveawayWinners(count);
	control("POST", QStringLiteral("giveaway/draw"), json(body), QStringLiteral("giveaway"),
		QStringLiteral("Action.Giveaway.Drawing"), [this](const QByteArray &) {
			QTimer::singleShot(2000, this, &LiveService::refreshEngage);
			return QString();
		});
}

void LiveService::endGiveaway()
{
	control("POST", QStringLiteral("giveaway/end"), QByteArray(), QStringLiteral("giveaway"),
		QStringLiteral("Action.Giveaway.Ended"), [this](const QByteArray &) {
			QTimer::singleShot(2000, this, &LiveService::refreshEngage);
			return QString();
		});
}

// --- Shield mode, raids, goals, songs ---------------------------------------------------

void LiveService::setShield(bool on)
{
	QJsonObject body;
	body["active"] = on;
	control("PUT", QStringLiteral("shield"), json(body), QStringLiteral("shield"),
		on ? QStringLiteral("Action.Shield.On") : QStringLiteral("Action.Shield.Off"),
		[this](const QByteArray &answer) {
			bool active = false;
			if (parseShieldActive(answer, &active)) {
				shield_ = active;
				emit engageChanged();
			}
			return QString();
		});
}

void LiveService::raid(const QString &login)
{
	const QByteArray body = raidBody(login);
	if (body.isEmpty())
		return;
	control("POST", QStringLiteral("raid"), body, QStringLiteral("raid"), QStringLiteral("Action.Raid.Started"),
		[this](const QByteArray &) {
			raidPendingUntil_ = QDateTime::currentMSecsSinceEpoch() + kRaidWindowMs;
			emit engageChanged();
			QTimer::singleShot(int(kRaidWindowMs) + 500, this, &LiveService::engageChanged);
			return QString();
		});
}

void LiveService::cancelRaid()
{
	control("DELETE", QStringLiteral("raid"), QByteArray(), QStringLiteral("raid"),
		QStringLiteral("Action.Raid.Cancelled"), [this](const QByteArray &) {
			raidPendingUntil_ = 0;
			emit engageChanged();
			return QString();
		});
}

bool LiveService::raidPending() const
{
	return raidPendingUntil_ > QDateTime::currentMSecsSinceEpoch();
}

void LiveService::addToGoal(const QString &overlayId, int amount)
{
	if (!isOverlayId(overlayId))
		return;
	QJsonObject body;
	body["amount"] = qBound(1, amount, 100000);
	control("POST", QStringLiteral("overlays/") + overlayId + QStringLiteral("/goal/add"), json(body),
		QStringLiteral("goal"), QStringLiteral("Action.Goal.Done"), [this](const QByteArray &answer) {
			// "Goal: 41 / 50" ("key|arg|arg": the dock fills the numbers in).
			const GoalProgress g = parseGoal(answer);
			return g.valid ? QStringLiteral("Action.Goal.Progress|%1|%2").arg(g.current).arg(g.target)
				       : QString();
		});
}

void LiveService::refreshGoalOverlays()
{
	if (goalsAsked_ || !supports(LiveFeature::Goal))
		return;
	goalsAsked_ = true;
	BluFoxApi::instance().fetchLayout(this, [this](int status, const QByteArray &body) {
		if (status != 200) {
			goalsAsked_ = false; // ask again next time
			return;
		}
		Layout layout;
		if (!parseLayout(body, layout))
			return;
		// Only ids and names are kept: never the overlay links.
		goals_.clear();
		for (const LayoutOverlay &o : layout.overlays)
			if (o.kind == OverlayKind::Goal && isOverlayId(o.id))
				goals_.push_back({o.id, o.name});
		emit goalsChanged();
	});
}

void LiveService::skipSong()
{
	control("POST", QStringLiteral("songs/skip"), QByteArray(), QStringLiteral("song"),
		QStringLiteral("Action.SkipSong.Done"));
}

// --- box art ------------------------------------------------------------------------------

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
	engageTimer_.stop();
	wanted_ = false;
	engageWanted_ = false;
	chatModesWanted_ = false;
}

} // namespace blufox
