// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "quick_actions.hpp"

#include <set>
#include <string>

using namespace blufox;

int main()
{
	// Twenty actions, each with its own key.
	std::set<std::string> keys;
	for (const QuickActionInfo &info : quickActionCatalog()) {
		keys.insert(info.key);
		CHECK(quickActionFromKey(info.key) == info.id);
		CHECK(quickActionInfo(info.id).key == std::string(info.key));
	}
	CHECK_EQ(int(keys.size()), kQuickActionCount);
	CHECK(!quickActionFromKey("nope").has_value());

	// The board's six, in its order.
	QuickActionLayout l = defaultQuickActions();
	CHECK_EQ(int(l.chosen.size()), kLiveQuickActions);
	CHECK(l.chosen[0] == QuickAction::Marker);
	CHECK(l.chosen[2] == QuickAction::RunAd);
	CHECK(l.chosen[5] == QuickAction::ReplayAlert);
	CHECK_EQ(int(moreQuickActions(l).size()), kQuickActionCount - kLiveQuickActions);

	// Up to twelve, no repeats.
	CHECK(!addQuickAction(l, QuickAction::Marker));
	for (const QuickAction a : moreQuickActions(defaultQuickActions()))
		addQuickAction(l, a);
	CHECK_EQ(int(l.chosen.size()), kMaxQuickActions);
	CHECK(!addQuickAction(l, QuickAction::GoalPlusOne));
	CHECK(removeQuickAction(l, QuickAction::Clip));
	CHECK(!removeQuickAction(l, QuickAction::Clip));
	CHECK_EQ(int(l.chosen.size()), kMaxQuickActions - 1);

	// Reorder.
	l = defaultQuickActions();
	CHECK(moveQuickAction(l, 0, 2));
	CHECK(l.chosen[0] == QuickAction::Clip && l.chosen[1] == QuickAction::RunAd &&
	      l.chosen[2] == QuickAction::Marker);
	CHECK(!moveQuickAction(l, 0, 9));
	CHECK(!moveQuickAction(l, -1, 0));
	CHECK(!moveQuickAction(l, 1, 1));

	// Twitch's ad lengths.
	CHECK_EQ(clampAdLength(180), 180);
	CHECK_EQ(clampAdLength(10), 30);
	CHECK_EQ(clampAdLength(100), 90);
	CHECK_EQ(clampAdLength(999), 180);

	// Round trip, with separators in a scene name.
	l = defaultQuickActions();
	addQuickAction(l, QuickAction::ShoutOut);
	l.columns = 4;
	l.ad.lengthSeconds = 90;
	l.ad.beforeScene = "BRB, 100% | back=soon";
	l.ad.backAfter = false;
	l.clip.alsoMarker = true;
	l.brbScene = "Be right back";
	const QuickActionLayout r = parseQuickActions(serializeQuickActions(l));
	CHECK(r.chosen == l.chosen);
	CHECK_EQ(r.columns, 4);
	CHECK_EQ(r.ad.lengthSeconds, 90);
	CHECK_EQ(r.ad.beforeScene, l.ad.beforeScene);
	CHECK(!r.ad.backAfter);
	CHECK(r.clip.alsoMarker);
	CHECK_EQ(r.brbScene, std::string("Be right back"));

	// Empty or broken text: the defaults, never a crash.
	CHECK(parseQuickActions("").chosen == defaultQuickActions().chosen);
	const QuickActionLayout bad = parseQuickActions("marker,marker,zzz,clip|cols=9|ad=7|clip|brb=%Z");
	CHECK_EQ(int(bad.chosen.size()), 2);
	CHECK_EQ(bad.columns, 3);
	CHECK_EQ(bad.ad.lengthSeconds, 30);
	CHECK_EQ(bad.brbScene, std::string("%Z"));
	std::string many;
	for (const QuickActionInfo &info : quickActionCatalog())
		many += std::string(info.key) + ",";
	CHECK_EQ(int(parseQuickActions(many).chosen.size()), kMaxQuickActions);

	// Choices typed with commas: trimmed, no empties, no repeats, Twitch's lengths.
	const auto choices = splitChoices(" Yes , no,, YES ,Maybe later than you think, Four, Five, Six", 5, 25);
	CHECK_EQ(int(choices.size()), 5);
	CHECK_EQ(choices[0], std::string("Yes"));
	CHECK_EQ(choices[1], std::string("no"));
	CHECK_EQ(choices[2], std::string("Maybe later than you thin"));
	CHECK_EQ(choices[4], std::string("Five"));
	CHECK_EQ(joinChoices({"A", "B"}), std::string("A, B"));
	// Never half a character: "\u00e9" is two bytes in UTF-8.
	CHECK_EQ(cutText("\xc3\xa9\xc3\xa9\xc3\xa9", 2), std::string("\xc3\xa9\xc3\xa9"));
	CHECK_EQ(cutText("  ab  ", 10), std::string("ab"));

	// Limits.
	CHECK_EQ(clampPollSeconds(5), 15);
	CHECK_EQ(clampPollSeconds(9999), 1800);
	CHECK_EQ(clampPredictionSeconds(15), 30);
	CHECK_EQ(clampGiveawayMinutes(-3), 0);
	CHECK_EQ(clampGiveawayMinutes(500), 120);
	CHECK_EQ(clampGiveawayWinners(0), 1);
	CHECK_EQ(clampGiveawayWinners(40), 10);
	CHECK_EQ(cleanTwitchLogin(" @Mira_Plays "), std::string("mira_plays"));
	CHECK(cleanTwitchLogin("mira plays").empty());
	CHECK(cleanTwitchLogin("abcdefghijklmnopqrstuvwxyz").empty());
	CHECK(cleanTwitchLogin("").empty());

	// Poll, prediction, giveaway, goal and raid settings survive the round trip,
	// separators and all.
	QuickActionLayout e = defaultQuickActions();
	CHECK(!pollReady(e.poll));
	CHECK(!predictionReady(e.prediction));
	CHECK(!giveawayReady(e.giveaway));
	e.poll.title = "Next map, which one?";
	e.poll.choices = {"Ascent; or", "Bind|Haven", "100% Lotus"};
	e.poll.seconds = 300;
	e.prediction.title = "Do we win = yes?";
	e.prediction.outcomes = {"Yes", "No"};
	e.prediction.seconds = 600;
	e.giveaway.prize = "A key, for real";
	e.giveaway.keyword = "!join";
	e.giveaway.minutes = 10;
	e.giveaway.winners = 3;
	e.giveaway.who = GiveawayWho::Followers;
	e.goalOverlay = "goal_1";
	e.raidLogin = "mira_plays";
	const QuickActionLayout er = parseQuickActions(serializeQuickActions(e));
	CHECK(pollReady(er.poll));
	CHECK_EQ(er.poll.title, e.poll.title);
	CHECK(er.poll.choices == e.poll.choices);
	CHECK_EQ(er.poll.seconds, 300);
	CHECK_EQ(er.prediction.title, e.prediction.title);
	CHECK(er.prediction.outcomes == e.prediction.outcomes);
	CHECK_EQ(er.prediction.seconds, 600);
	CHECK_EQ(er.giveaway.prize, e.giveaway.prize);
	CHECK_EQ(er.giveaway.keyword, std::string("!join"));
	CHECK_EQ(er.giveaway.minutes, 10);
	CHECK_EQ(er.giveaway.winners, 3);
	CHECK(er.giveaway.who == GiveawayWho::Followers);
	CHECK_EQ(er.goalOverlay, std::string("goal_1"));
	CHECK_EQ(er.raidLogin, std::string("mira_plays"));
	// A settings line from before these existed keeps their defaults.
	const QuickActionLayout old = parseQuickActions("marker,poll|cols=3|ad=180,,1|clip=0|brb=");
	CHECK(old.chosen[1] == QuickAction::StartPoll);
	CHECK_EQ(old.poll.seconds, 120);
	CHECK_EQ(old.giveaway.keyword, std::string("!join"));
	// Out of range or broken values are clamped or dropped.
	const QuickActionLayout odd = parseQuickActions("poll|poll=5,T|pred=x|give=999,99,nobody|goal=../x|raid=a b");
	CHECK_EQ(odd.poll.seconds, 15);
	CHECK(odd.poll.choices.empty());
	CHECK_EQ(odd.prediction.seconds, 120);
	CHECK_EQ(odd.giveaway.minutes, 120);
	CHECK_EQ(odd.giveaway.winners, 10);
	CHECK(odd.giveaway.who == GiveawayWho::Everyone);
	CHECK(odd.goalOverlay.empty());
	CHECK(odd.raidLogin.empty());

	TEST_MAIN_END();
}
