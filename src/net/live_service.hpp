// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's link to BluFox Live beyond the channel summary: the alert queue
// (what plays, what waits, what played) and the actions on it, Twitch actions
// (ad, shout-out, thank in chat), the stream info editor and box art.
//
// Routes are the OBS API's (docs/API.md, "Alert queue and actions"). Where
// BluFox has no route yet, the call stays behind supports(): the dock hides
// what can't work instead of showing a button that does nothing.
#pragma once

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
	StreamInfo,     // category search and title/category/tags on every platform
	FollowersOnly,  // chat settings
	ChatSend,       // send and moderate from the chat window
	PostHighlights, // post the stream's moments to Discord
	Polls,          // polls, predictions, giveaways, Shield mode, emote-only, songs, raids, goals
};

struct CategoryResult {
	QString id;
	QString name;
	QString boxArtUrl; // template with {width}x{height}
	int viewers = -1;  // people watching it on Twitch now, -1 unknown
};

struct StreamInfoUpdate {
	QString title;
	QString categoryId;
	QStringList tags;
	QStringList platforms; // "twitch", "youtube", "kick"
};

class LiveService : public QObject {
	Q_OBJECT

public:
	static LiveService &instance();

	bool supports(LiveFeature f) const;
	// Whether a quick action can run with this BluFox and this connection.
	bool canRun(QuickAction a) const;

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

	// Stream info (needs LiveFeature::StreamInfo; otherwise 'done' gets nothing).
	void searchCategories(const QString &query, QObject *context,
			      std::function<void(const QVector<CategoryResult> &)> done);
	void updateStreamInfo(const StreamInfoUpdate &update);

	// Box art from Twitch's CDN at 2x for a 36 x 48 tile, cached for the
	// session (and on disk): null until it has loaded, then boxArtLoaded().
	QImage boxArt(const QString &templ);

	void shutdown();

signals:
	void queueChanged();
	// action: "skip", "pause", "replay", "test", "brb", "ad", "shoutout",
	// "thank", "streaminfo"; textKey is a locale key.
	void actionFinished(const QString &action, bool ok, const QString &textKey);
	// BRB was turned on or off by BluFox's answer.
	void brbChanged(bool on);
	void boxArtLoaded(const QString &templ);

private:
	LiveService();
	void schedule();
	void applyQueue(const QByteArray &body);
	void control(const char *method, const QString &path, const QByteArray &json, const QString &action,
		     const QString &okKey);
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
};

} // namespace blufox
