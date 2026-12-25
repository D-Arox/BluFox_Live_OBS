// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's quick actions: the 20 actions there are, the ones the streamer
// picked (up to 12, in their order) and each action's own settings. Pure
// C++17, unit tested. The dock, the hotkeys and the mini bar all read the
// same list, so a button keeps its place and its key everywhere.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace blufox {

enum class QuickAction {
	Marker,
	Clip,
	RunAd,
	PauseAlerts,
	Brb,
	ReplayAlert,
	ShoutOut,
	StartPoll,
	Giveaway,
	ShieldMode,
	MuteMic,
	SaveReplay,
	EmoteOnly,
	Prediction,
	SkipSong,
	HideChatOverlay,
	TestAlert,
	Raid,
	StartRecording,
	GoalPlusOne,
};

constexpr int kQuickActionCount = 20;
constexpr int kMaxQuickActions = 12;
constexpr int kLiveQuickActions = 6; // the live screen shows the first six

// Where an action runs: in OBS itself, or through BluFox (needs a connection).
enum class ActionRuns { Obs, BluFox };

struct QuickActionInfo {
	QuickAction id;
	const char *key;      // stable id in the settings file, e.g. "marker"
	const char *icon;     // line icon name
	const char *labelKey; // locale key of its name
	ActionRuns runs;
};

const std::array<QuickActionInfo, kQuickActionCount> &quickActionCatalog();
const QuickActionInfo &quickActionInfo(QuickAction a);
std::optional<QuickAction> quickActionFromKey(std::string_view key);

// What "Run ad" does around the ad.
struct AdSettings {
	int lengthSeconds = 180; // Twitch's lengths: 30, 60, 90, 120, 150, 180
	std::string beforeScene; // empty: stay on the current scene
	bool backAfter = true;   // go back to the scene before the ad when it ends
};

struct ClipSettings {
	bool alsoMarker = false; // a clip also drops a stream marker
};

// "Start poll": a Twitch poll (Twitch's limits: title 60 characters, 2 to 5
// choices of 25, 15 to 1800 seconds).
struct PollSettings {
	std::string title;
	std::vector<std::string> choices;
	int seconds = 120;
};

// "Prediction": a Twitch prediction (title 45 characters, 2 to 10 outcomes
// of 25, a betting window of 30 to 1800 seconds).
struct PredictionSettings {
	std::string title;
	std::vector<std::string> outcomes;
	int seconds = 120;
};

enum class GiveawayWho { Everyone, Followers, Subs };

// "Giveaway": BluFox's chat giveaway (prize 80 characters, keyword 50,
// 1 to 120 minutes or open until ended, 1 to 10 winners).
struct GiveawaySettings {
	std::string prize;
	std::string keyword = "!join";
	int minutes = 0; // 0: open until it is ended
	int winners = 1;
	GiveawayWho who = GiveawayWho::Everyone;
};

constexpr int kPollTitleMax = 60;
constexpr int kPollChoicesMax = 5;
constexpr int kPredictionTitleMax = 45;
constexpr int kPredictionOutcomesMax = 10;
constexpr int kChoiceMax = 25;
constexpr int kGiveawayPrizeMax = 80;
constexpr int kGiveawayKeywordMax = 50;

struct QuickActionLayout {
	std::vector<QuickAction> chosen; // in order, at most kMaxQuickActions
	int columns = 3;                 // 2, 3 or 4
	AdSettings ad;
	ClipSettings clip;
	std::string brbScene; // the scene BRB switches to; empty: the first scene called "BRB"/"Be right back"
	PollSettings poll;
	PredictionSettings prediction;
	GiveawaySettings giveaway;
	std::string goalOverlay; // "Goal +1": the goal overlay's id; empty: the only goal there is
	std::string raidLogin;   // "Raid": the channel to raid; empty: ask each time
};

QuickActionLayout defaultQuickActions();

// False when it is already there or the list is full.
bool addQuickAction(QuickActionLayout &layout, QuickAction a);
bool removeQuickAction(QuickActionLayout &layout, QuickAction a);
// Moves the action at 'from' to 'to' (both indexes into chosen).
bool moveQuickAction(QuickActionLayout &layout, int from, int to);
bool hasQuickAction(const QuickActionLayout &layout, QuickAction a);
// The actions not chosen yet, in catalog order.
std::vector<QuickAction> moreQuickActions(const QuickActionLayout &layout);

// A valid ad length: the nearest of Twitch's lengths.
int clampAdLength(int seconds);

// Twitch's limits for each setting.
int clampPollSeconds(int seconds);       // 15..1800
int clampPredictionSeconds(int seconds); // 30..1800
int clampGiveawayMinutes(int minutes);   // 0 (open) or 1..120
int clampGiveawayWinners(int winners);   // 1..10

// "Yes, No, Maybe" into choices: split at commas, trimmed, empty ones and
// repeats (ignoring case) dropped, each cut to maxLength characters, at most
// maxItems.
std::vector<std::string> splitChoices(std::string_view text, int maxItems, int maxLength);
std::string joinChoices(const std::vector<std::string> &choices);
// Cut to at most 'max' characters (UTF-8 code points, never half of one),
// trimmed of spaces at both ends.
std::string cutText(std::string_view text, int max);

// Enough to start without asking: a title and at least two choices.
bool pollReady(const PollSettings &s);
bool predictionReady(const PredictionSettings &s);
bool giveawayReady(const GiveawaySettings &s);

// A Twitch login as BluFox's raid route takes it: 1 to 25 letters, digits
// or underscores, an "@" in front allowed and dropped. Empty when invalid.
std::string cleanTwitchLogin(std::string_view text);

const char *giveawayWhoId(GiveawayWho who); // "everyone", "followers", "subs"
GiveawayWho parseGiveawayWho(std::string_view id);

// "marker,clip,ad|cols=3|ad=180,BRB,1|clip=0|brb=|poll=…|pred=…|give=…|goal=|raid="
// — unknown keys are skipped, repeats dropped, the list cut at kMaxQuickActions.
std::string serializeQuickActions(const QuickActionLayout &layout);
QuickActionLayout parseQuickActions(std::string_view text);

} // namespace blufox
