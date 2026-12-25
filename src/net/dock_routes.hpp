// SPDX-License-Identifier: GPL-2.0-or-later
// The bodies the dock sends to BluFox's dock routes and the answers it reads
// (docs/API.md, "Dock routes"): the alert queue, the category search and
// "Update on Twitch", chat modes, the chat window, polls, predictions, the
// chat giveaway, Shield mode, raids, Goal +1, highlights and the recap.
//
// Everything is checked here: lengths are cut to BluFox's (and Twitch's)
// limits before sending, answers are read strictly, and a link that is not
// on its allowlist (box art: Twitch's CDN; highlights: discord.com) is
// dropped. Only needs QtCore, so it is unit tested.
#pragma once

#include "../core/activity.hpp"
#include "../core/quick_actions.hpp"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace blufox {

// --- errors -------------------------------------------------------------------

// The "code" of an error answer ({"error":"…","code":"…"}), or "" when there is none.
QString routeErrorCode(const QByteArray &body);

// --- alert queue --------------------------------------------------------------

constexpr int kQueueMaxEntries = 60;

// GET alerts/queue (and the queue routes' answers). False for anything that
// isn't a queue object. 'receivedAt' is the local time the answer arrived.
bool parseQueueView(const QByteArray &body, int64_t receivedAt, QueueView &out);

// --- stream info --------------------------------------------------------------

struct CategoryResult {
	QString id;
	QString name;
	QString boxArtUrl; // template with {width}x{height}, on Twitch's CDN; empty otherwise
	int viewers = -1;  // people watching it on Twitch now, -1 unknown
};

// A box art link as the dock may load it: Twitch's "{width}x{height}"
// template on https://static-cdn.jtvnw.net/ (checked with a size filled in).
bool isBoxArtTemplate(const QString &url);

// GET categories?q= : at most 20, without bad ids or names.
QVector<CategoryResult> parseCategories(const QByteArray &body);
// The query as the route takes it (2 to 100 characters), percent-encoded; empty when too short.
QString categoryQuery(const QString &text);

struct StreamInfoUpdate {
	QString title;      // empty: unchanged
	QString categoryId; // empty: unchanged
	QStringList tags;   // sent when tagsChanged
	bool tagsChanged = false;
	QStringList platforms; // "twitch", "youtube", "kick"
};

constexpr int kTitleMax = 140;
constexpr int kTagsMax = 10;
constexpr int kTagMax = 25;

// A tag as Twitch takes it: letters and digits only, at most 25. Empty when nothing is left.
QString cleanTag(const QString &text);
// POST channel/info. Empty when there is nothing to change or no platform.
QByteArray streamInfoBody(const StreamInfoUpdate &u);

struct StreamInfoResult {
	bool ok = false;
	QMap<QString, QString> results; // platform -> "ok" or a code ("not_supported", "missing_scope", …)
};
StreamInfoResult parseStreamInfoResult(const QByteArray &body);

// --- chat modes ---------------------------------------------------------------

struct ChatModes {
	bool valid = false;
	bool followersOnly = false;
	int followersOnlyMinutes = -1; // -1: unknown / off
	bool emoteOnly = false;
};
ChatModes parseChatModes(const QByteArray &body);
// PUT chat/settings: only the switches given.
QByteArray chatModesBody(std::optional<bool> followersOnly, std::optional<int> followersOnlyMinutes,
			 std::optional<bool> emoteOnly);

// --- the chat window ----------------------------------------------------------

constexpr int kChatSendMax = 500;
// The text as sent: spaces folded, trimmed, at most 500 characters. Empty when nothing is left.
QString cleanChatText(const QString &text);
// POST chat/send. Empty when there is no text.
QByteArray chatSendBody(const QString &text);

enum class ModAction { Delete, Timeout, Ban };
// POST chat/moderate, by message id. Empty when the id isn't one BluFox takes.
QByteArray chatModerateBody(const QString &platform, ModAction action, const QString &messageId, int seconds = 600);
bool isChatMessageId(const QString &id);

// --- after the stream ---------------------------------------------------------

struct Highlight {
	QString kind;   // "marker", "clip", "raid"
	int64_t at = 0; // ms epoch
	QString title;
};
// POST highlights/discord: 1 to 20, titles at most 140. Empty when none is valid.
QByteArray highlightsBody(const QVector<Highlight> &moments);
// The card's link, only when it is https://discord.com/channels/…
QString parseHighlightsUrl(const QByteArray &body);

// GET stream/recap: the last stream's numbers from BluFox's statistics.
struct ServerRecap {
	bool valid = false;
	QString sessionId;
	bool live = false;
	int64_t startedAt = 0; // ms epoch
	int64_t endedAt = 0;   // 0: still live
	int peakViewers = -1;
	int follows = 0;
	int subs = 0;
	int bits = 0;
	int raids = 0;
	int clips = 0;
	bool tipsKnown = false; // null: BluFox doesn't store tips per stream
	int tipsCount = 0;
	QString tipsAmount;
};
ServerRecap parseRecap(const QByteArray &body);
// The recap is about the stream the dock just saw: it started within ten
// minutes of the dock's start.
bool recapMatches(const ServerRecap &r, int64_t streamStartedAt);

// --- quick actions ------------------------------------------------------------

QByteArray pollBody(const PollSettings &s);
QByteArray predictionBody(const PredictionSettings &s);
QByteArray giveawayStartBody(const GiveawaySettings &s);

struct PollState {
	QString id;
	QString title;
	QString status; // "ACTIVE", "LOCKED", …
	struct Choice {
		QString id;
		QString title;
	};
	QVector<Choice> choices; // a poll's choices or a prediction's outcomes
};

// GET polls: the running poll and prediction (a prediction also while locked).
struct PollsState {
	bool valid = false;
	bool canManage = false;
	std::optional<PollState> poll;
	std::optional<PollState> prediction;
};
PollsState parsePollsState(const QByteArray &body);
// A poll's or prediction's id as the routes take it (Twitch ids: letters, digits and dashes).
bool isTwitchObjectId(const QString &id);

// GET giveaway: the running (or closed, not yet ended) giveaway.
struct GiveawayState {
	bool valid = false;
	bool running = false;
	bool open = false; // still taking entries
	QString prize;
	QString keyword;
	int entrants = 0;
	int winnersWanted = 1;
	QStringList winners;
};
GiveawayState parseGiveaway(const QByteArray &body);

// PUT shield: {"active": …}. False when the answer doesn't say.
bool parseShieldActive(const QByteArray &body, bool *active);
// POST raid. Empty when the login isn't valid.
QByteArray raidBody(const QString &login);
// POST overlays/<id>/goal/add: the goal after it.
struct GoalProgress {
	bool valid = false;
	int current = 0;
	int target = 0;
};
GoalProgress parseGoal(const QByteArray &body);
bool isOverlayId(const QString &id);

} // namespace blufox
