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

struct QuickActionLayout {
	std::vector<QuickAction> chosen; // in order, at most kMaxQuickActions
	int columns = 3;                 // 2, 3 or 4
	AdSettings ad;
	ClipSettings clip;
	std::string brbScene; // the scene BRB switches to; empty: the first scene called "BRB"/"Be right back"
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

// "marker,clip,ad|cols=3|ad=180,BRB,1|clip=0|brb=" — unknown keys are
// skipped, repeats dropped, the list cut at kMaxQuickActions.
std::string serializeQuickActions(const QuickActionLayout &layout);
QuickActionLayout parseQuickActions(std::string_view text);

} // namespace blufox
