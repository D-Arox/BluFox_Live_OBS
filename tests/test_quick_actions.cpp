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

	TEST_MAIN_END();
}
