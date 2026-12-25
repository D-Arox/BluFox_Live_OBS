// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's link to BluFox Live beyond the channel summary: the alert queue
// (what plays, what waits, what played) and the actions on it, Twitch actions
// (ad, shout-out, thank in chat, Shield mode, raids, chat modes), the stream
// info editor and box art, the chat window's sending and moderating, polls,
// predictions, the chat giveaway, Goal +1, skip song, highlights and the recap.
//
// Routes are the OBS API's (docs/API.md). Bodies and answers are built and
// read in dock_routes.cpp. What BluFox can't do stays behind supports() or
// is answered honestly: the dock hides what can't work instead of showing a
// button that does nothing.
#pragma once

#include "dock_routes.hpp"

#include "../core/activity.hpp"
#include "../core/quick_actions.hpp"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <functional>
#include <optional>

namespace blufox {

// What this connection may do with the alert queue.
enum class QueueAccess {
	Unknown,        // not asked yet, or BluFox isn't answering
	Ok,             // reading works
	NeedsReconnect, // the connection is older than the alert queue (403 insufficient_scope)
	NotAllowed,     // 403: this person's role, or BluFox Live isn't on for them
};

// Things the dock may offer that need a BluFox route.
enum class LiveFeature {
	AlertQueue,     // GET alerts/queue and its actions
	Ads,            // POST ads/commercial
	ShoutOut,       // POST shoutout
	Thank,          // POST chat/thank
	StreamInfo,     // category search, title / category / tags (Twitch; YouTube and Kick answer not_supported)
	ChatModes,      // followers-only and emote-only (GET / PUT chat/settings)
	ChatSend,       // send from the chat window as yourself
	ChatModerate,   // delete / time out / ban from the chat window (done by the BluFox bot)
	PostHighlights, // post the stream's moments to Discord
	Recap,          // the last stream's numbers from BluFox's statistics
	Polls,          // polls
	Predictions,    // predictions
	Giveaway,       // the chat giveaway
	Shield,         // Shield mode
	Raid,           // raid out
	Goal,           // Goal +1 on a goal overlay
	Songs,          // skip song (song requests are off on BluFox for now: 409 songs_off)
};

struct GoalOverlay {
	QString id;
	QString name;
};

class LiveService : public QObject {
	Q_OBJECT

public:
	static LiveService &instance();

	bool supports(LiveFeature f) const;
	// Whether a quick action can run with this BluFox and this connection.
	bool canRun(QuickAction a) const;
	// Song requests are switched off on BluFox (409 songs_off): Skip song can't work.
	bool songsOff() const { return songsOff_; }

	// The alert queue is polled while something shows it: 'fast' (every 2 s)
	// while the Activity tab or the live view is on screen, otherwise slowly.
	void setQueueWanted(bool wanted, bool fast);
	const QueueView &queue() const { return queue_; }
	QueueAccess queueAccess() const { return access_; }
	void refreshQueue();

	void skip(const QString &qid = QString());
	void setAlertsPaused(bool paused);
	void replay(const QString &qid);
	void testAlert(const QString &kind = QStringLiteral("follow"));
	void setBrb(bool on);
	void runAd(int lengthSeconds);
	void shoutOut(const QString &qid);
	void thank(const QString &qid, const QString &text = QString());

	// Stream info: search as you type (2 characters or more), then title,
	// category and tags. 'done' gets the results (empty on any failure).
	void searchCategories(const QString &query, QObject *context,
			      std::function<void(const QVector<CategoryResult> &)> done);
	void updateStreamInfo(const StreamInfoUpdate &update);
	// What BluFox answered for each platform the last time ("ok",
	// "not_supported", …). YouTube and Kick start as not_supported: BluFox
	// has no connection that may change them (docs/API.md).
	QString infoResult(const QString &platform) const { return infoResults_.value(platform); }
	// The box art template of a category found by its name (for a raider's
	// game); empty until a search found it, then boxArtFound().
	QString boxArtFor(const QString &categoryName);

	// Box art from Twitch's CDN at 2x for a 36 x 48 tile, cached for the
	// session (and on disk): null until it has loaded, then boxArtLoaded().
	QImage boxArt(const QString &templ);

	// Followers-only and emote-only (GET / PUT chat/settings).
	const ChatModes &chatModes() const { return chatModes_; }
	void refreshChatModes();
	void setFollowersOnly(bool on);
	void setEmoteOnly(bool on);
	// Emote-only the other way round from how Twitch has it right now.
	void toggleEmoteOnly();

	// The chat window: a line as the person's own Twitch account, and
	// moderation by message id (the BluFox bot carries it out).
	void sendChat(const QString &text, QObject *context, std::function<void(bool ok, const QString &textKey)> done);
	void moderate(const QString &messageId, ModAction action);

	// After the stream.
	void postHighlights(const QVector<Highlight> &moments);
	void refreshRecap();
	const ServerRecap &recap() const { return recap_; }

	// Polls, predictions and the chat giveaway (and the chat modes, for
	// Emote-only): their state is asked for while a quick action shows it.
	void setEngageWanted(bool wanted, bool chatModes);
	const PollsState &polls() const { return polls_; }
	const GiveawayState &giveaway() const { return giveaway_; }
	void refreshEngage();
	void startPoll(const PollSettings &s);
	void endPoll();
	void startPrediction(const PredictionSettings &s);
	void lockPrediction();
	void resolvePrediction(const QString &outcomeId);
	void cancelPrediction();
	void startGiveaway(const GiveawaySettings &s);
	void drawGiveaway(int count);
	void endGiveaway();

	// Shield mode: on / off as BluFox last answered (unknown until then).
	std::optional<bool> shieldActive() const { return shield_; }
	void setShield(bool on);
	// Raid out, and cancelling it before Twitch sends everyone over.
	void raid(const QString &login);
	void cancelRaid();
	bool raidPending() const;
	// Goal +1 on one of the channel's goal overlays (from GET layout).
	void addToGoal(const QString &overlayId, int amount = 1);
	const QVector<GoalOverlay> &goalOverlays() const { return goals_; }
	void refreshGoalOverlays();
	void skipSong();

	void shutdown();

signals:
	void queueChanged();
	// action: "skip", "pause", "replay", "test", "brb", "ad", "shoutout",
	// "thank", "streaminfo", "chatmodes", "moderate", "highlights", "poll",
	// "prediction", "giveaway", "shield", "raid", "goal", "song"; textKey is
	// a locale key, or "key|arg|…" with numbers to fill in.
	void actionFinished(const QString &action, bool ok, const QString &textKey);
	// BRB was turned on or off by BluFox's answer.
	void brbChanged(bool on);
	void boxArtLoaded(const QString &templ);
	void boxArtFound(const QString &categoryName);
	void chatModesChanged();
	void engageChanged(); // polls, predictions, the giveaway, Shield mode, raids, songs
	void recapChanged();
	void goalsChanged();
	// A chat line was handed to the BluFox bot to delete (to check it went).
	void deleteQueued(const QString &messageId);

private:
	LiveService();
	void schedule();
	void applyQueue(const QByteArray &body);
	void control(const char *method, const QString &path, const QByteArray &json, const QString &action,
		     const QString &okKey, std::function<QString(const QByteArray &)> onOk = nullptr);
	QString errorKey(const QString &action, int status, const QByteArray &body);
	QString cachePath(const QString &url) const;

	QueueView queue_;
	QueueAccess access_ = QueueAccess::Unknown;
	QTimer pollTimer_;
	bool wanted_ = false;
	bool fast_ = false;
	bool inFlight_ = false;
	int failures_ = 0;
	QHash<QString, QImage> boxArt_;
	QSet<QString> boxArtLoading_;
	QHash<QString, QString> infoResults_;
	QHash<QString, QString> artByName_; // lower-case category name -> template ("" while asked)

	ChatModes chatModes_;
	bool chatModesInFlight_ = false;

	ServerRecap recap_;

	QTimer engageTimer_;
	bool engageWanted_ = false;
	bool chatModesWanted_ = false;
	PollsState polls_;
	GiveawayState giveaway_;
	std::optional<bool> shield_;
	qint64 raidPendingUntil_ = 0;
	bool songsOff_ = false;
	QVector<GoalOverlay> goals_;
	bool goalsAsked_ = false;
};

} // namespace blufox
