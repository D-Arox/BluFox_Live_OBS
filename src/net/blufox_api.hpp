// SPDX-License-Identifier: GPL-2.0-or-later
// Client for the BluFox OBS API (see docs/API.md). Everything here is
// optional: the plugin multistreams without it.
#pragma once

#include "../core/chat_feed.hpp"

#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <functional>
#include <optional>
#include <string>

namespace blufox {

struct RaidInfo {
	QString from; // empty: BluFox doesn't know who raided (yet)
	int viewers = 0;
	QDateTime at;
};

// GET /channel. Every number is -1 when the server sent null ("unknown").
struct ChannelSummary {
	bool valid = false;
	QString displayName;
	QString profileImageUrl; // only kept when it is on the image allowlist
	bool live = false;
	QDateTime startedAt;
	QString title;
	int viewers = -1;
	int chatPerMinute = -1;
	QDateTime nextAdAt;    // invalid: no ad scheduled or not visible
	int momentsToday = -1; // -1: not available yet (never shown as 0)
	std::optional<RaidInfo> lastRaid;
	bool canTitle = false;
	bool canClip = false;
	bool canMarker = false;
};

// The dock's chat (GET chat). DOCK ONLY: never an OBS source, scene item or
// output (Twitch's Terms of Service forbid merged chat on the Twitch stream).
enum class ChatState {
	Off,            // not polling (signed out, or the chat is hidden)
	Loading,        // waiting for the first answer
	Ok,             // lines are coming
	NeedsReconnect, // this connection was made before chat existed: connect again
	NotAllowed,     // the person's role on the channel doesn't allow reading the chat
	Unreachable,    // BluFox isn't answering; retrying
};

class BluFoxApi : public QObject {
	Q_OBJECT

public:
	static BluFoxApi &instance();

	bool isSignedIn() const { return !token_.empty(); }
	const ChannelSummary &summary() const { return summary_; }
	static QString dashboardUrl();

	void loadStoredToken();
	void startDeviceLogin();
	void cancelDeviceLogin();
	void signOut(); // revokes on the server, then forgets locally

	void setPolling(bool active);
	void refreshSummary();
	void setTitle(const QString &title);
	// POST /stream {"state":"live"|"ended"}. Nothing else is reported.
	void reportLive();
	void reportEnd();
	void createClip();
	void addMarker();

	// Polls GET chat while 'active' (the dock's chat is open) and signed in.
	void setChatActive(bool active);
	const ChatFeed &chat() const { return chat_; }
	ChatState chatState() const { return chatState_; }
	bool chatBotOn() const { return chatBotOn_; }
	bool youtubeChat() const { return youtubeChat_; }

	// The channel's profile picture (null: none, or not loaded: show the letter).
	const QImage &avatar() const { return avatar_; }

	// BluFox Live is available to this connection: signed in, and the server
	// answered the dock's summary (BluFox Live is staff-only; everyone else
	// gets 403 live_unavailable and never a summary).
	bool liveAvailable() const { return isSignedIn() && summary_.valid; }

	// GET /layout for "Build my scenes" (scene builder). 'done' gets the HTTP
	// status (0: no answer) and the body; 401 signs out as everywhere else.
	// The body carries overlay links with a personal key: never log it.
	void fetchLayout(QObject *context, std::function<void(int status, const QByteArray &body)> done);

	// The internet check against BluFox's server (docs/API.md): POST
	// speedtest/<path> with no body. 'done' gets the status (0: no answer)
	// and the body; 401 signs out as everywhere else.
	void speedtestPost(const std::string &path, QObject *context,
			   std::function<void(int status, const QByteArray &body)> done);
	// Where its test data goes: ".../speedtest/<testId>/chunk?step=".
	std::string speedtestChunkUrl(const std::string &testId) const;
	// A copy of the token for the test's upload thread (it wipes its copy).
	std::string speedtestToken() const { return token_; }

	void shutdown();

signals:
	// 'openUri' is verification_uri_complete when it passes the allowlist,
	// otherwise verification_uri.
	void deviceCodeReady(const QString &userCode, const QString &verificationUri, const QString &openUri,
			     int expiresInSeconds);
	void deviceLoginFinished(bool ok, const QString &errorTextKey);
	void signedInChanged(bool signedIn);
	void summaryUpdated();
	// action: "title", "clip", "marker", "signin"; textKey is a locale key
	void actionFinished(const QString &action, bool ok, const QString &textKey);
	void tokenRejected();
	void chatUpdated();
	void avatarUpdated();

private:
	BluFoxApi();
	std::string endpoint(const char *path) const;
	void post(const char *path, const QByteArray &json, std::function<void(int, const QByteArray &)> done,
		  bool auth = true);
	void get(const char *path, std::function<void(int, const QByteArray &)> done);
	bool handleAuthFailure(int status);
	static QString errorKeyFor(int status, const QByteArray &body);
	void pollDeviceToken();
	void setToken(std::string token);
	void pollChat();
	void scheduleChat(int serverHintMs);
	void setChatState(ChatState state);
	void loadAvatar(const QString &url);

	std::string token_;
	std::string deviceCode_;
	int pollIntervalMs_ = 5000;
	qint64 deviceExpiresAtMs_ = 0;
	QTimer devicePollTimer_;
	QTimer summaryTimer_;
	ChannelSummary summary_;
	bool polling_ = false;

	QTimer chatTimer_;
	bool chatActive_ = false;
	bool chatInFlight_ = false;
	int chatFailures_ = 0;
	QString chatCursor_;
	ChatFeed chat_;
	ChatState chatState_ = ChatState::Off;
	bool chatBotOn_ = true;
	bool youtubeChat_ = false;

	QString avatarUrl_; // the picture loaded (or being loaded)
	QImage avatar_;
};

} // namespace blufox
