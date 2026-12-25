// SPDX-License-Identifier: GPL-2.0-or-later
#include "activity.hpp"
#include "check.hpp"

#include <string>

using namespace blufox;

namespace {

QueueEntry entry(const char *id, AlertKind kind, const char *name)
{
	QueueEntry e;
	e.qid = std::string("q-") + id;
	e.eventId = std::string("e-") + id;
	e.kind = kind;
	e.platform = AlertPlatform::Twitch;
	e.userName = name;
	e.userLogin = name;
	return e;
}

} // namespace

int main()
{
	CHECK(parseAlertKind("raid") == AlertKind::Raid);
	CHECK(parseAlertKind("superchat") == AlertKind::SuperChat);
	CHECK(parseAlertKind("nope") == AlertKind::Unknown);
	CHECK(parseAlertPlatform("youtube") == AlertPlatform::YouTube);
	CHECK(parseAlertPlatform("kofi") == AlertPlatform::Kofi);
	CHECK_EQ(std::string(alertKindId(AlertKind::Gift)), std::string("gift"));

	// Filters.
	CHECK(matchesFilter(entry("1", AlertKind::Gift, "a"), EventFilter::Subs));
	CHECK(matchesFilter(entry("1", AlertKind::Resub, "a"), EventFilter::Subs));
	CHECK(!matchesFilter(entry("1", AlertKind::Follow, "a"), EventFilter::Subs));
	CHECK(matchesFilter(entry("1", AlertKind::Tip, "a"), EventFilter::Tips));
	CHECK(matchesFilter(entry("1", AlertKind::SuperChat, "a"), EventFilter::Tips));
	CHECK(matchesFilter(entry("1", AlertKind::Cheer, "a"), EventFilter::Bits));
	CHECK(matchesFilter(entry("1", AlertKind::Points, "a"), EventFilter::All));
	CHECK(!matchesFilter(entry("1", AlertKind::Points, "a"), EventFilter::Raids));

	// Progress, corrected for the clock difference.
	QueueView v;
	CHECK(playingProgress(v, 0) < 0.0);
	v.now = entry("1", AlertKind::Raid, "mira_plays");
	v.now->startedAt = 10000;
	v.now->durationMs = 8000;
	v.serverNow = 12000;
	v.receivedAt = 500000; // this PC's clock is far off
	CHECK(playingProgress(v, 500000) == 0.25);
	CHECK(playingProgress(v, 504000) == 0.75);
	CHECK(playingProgress(v, 600000) == 1.0);

	// Events: playing first, then played; tests out, replays once.
	QueueEntry replay = entry("2", AlertKind::Follow, "nightowl_42");
	replay.qid = "q-2b";
	replay.replay = true;
	QueueEntry test = entry("3", AlertKind::Sub, "me");
	test.test = true;
	v.played = {replay, entry("2", AlertKind::Follow, "nightowl_42"), test,
		    entry("4", AlertKind::Cheer, "strawb3rry")};
	auto list = eventList(v, EventFilter::All);
	CHECK_EQ(int(list.size()), 3);
	CHECK_EQ(list[0].userName, std::string("mira_plays"));
	CHECK_EQ(list[1].userName, std::string("nightowl_42"));
	CHECK_EQ(list[2].userName, std::string("strawb3rry"));
	CHECK_EQ(int(eventList(v, EventFilter::Bits).size()), 1);
	CHECK_EQ(int(eventList(v, EventFilter::Subs).size()), 0);

	// The moment card: a real raid playing or waiting.
	CHECK(pickMoment(v).has_value());
	v.now->test = true;
	CHECK(!pickMoment(v).has_value());
	v.next = {entry("5", AlertKind::Follow, "x"), entry("6", AlertKind::Raid, "lanternfly")};
	CHECK(pickMoment(v).has_value() && pickMoment(v)->userName == "lanternfly");

	CHECK(canThank(entry("7", AlertKind::Follow, "x")));
	CHECK(!canThank(test));

	// The recap counts each event once, never tests, never before the start.
	StreamRecap r;
	CHECK(!r.active());
	r.start(1000000);
	CHECK(r.active());
	r.viewers(100);
	r.viewers(1612);
	r.viewers(900);
	QueueEntry f = entry("10", AlertKind::Follow, "a");
	f.enqueuedAt = 1001000;
	r.event(f);
	r.event(f);
	QueueEntry old = entry("11", AlertKind::Follow, "b");
	old.enqueuedAt = 999000;
	r.event(old);
	r.event(test);
	QueueEntry gift = entry("12", AlertKind::Gift, "c");
	gift.amount = 5;
	r.event(gift);
	QueueEntry cheer = entry("13", AlertKind::Cheer, "d");
	cheer.bits = 500;
	r.event(cheer);
	QueueEntry raid = entry("14", AlertKind::Raid, "mira_plays");
	raid.viewers = 342;
	raid.enqueuedAt = 1000000 + 6002000;
	r.event(raid);
	r.marker(4360, "Marker");
	CHECK_EQ(r.peakViewers(), 1612);
	CHECK_EQ(r.follows(), 1);
	CHECK_EQ(r.subs(), 5);
	CHECK_EQ(r.bits(), 500);
	CHECK_EQ(int(r.moments().size()), 2);
	CHECK_EQ(r.moments()[0].positionSeconds, 6002);
	CHECK_EQ(r.moments()[1].kind, std::string("marker"));
	r.clip(1000000 + 7000000, "Clip");
	CHECK_EQ(int(r.moments().size()), 3);
	CHECK_EQ(r.moments()[2].kind, std::string("clip"));
	CHECK_EQ(r.moments()[2].positionSeconds, 7000);
	CHECK_EQ(r.momentAt(r.moments()[2]), int64_t(1000000 + 7000000));
	r.end(1000000 + 13260000);
	r.clip(1000000 + 14000000, "late"); // after the end: not kept
	CHECK_EQ(int(r.moments().size()), 3);
	CHECK(r.ended() && !r.active());
	CHECK_EQ(r.seconds(), 13260);
	r.viewers(5000); // after the end: not counted
	CHECK_EQ(r.peakViewers(), 1612);

	CHECK_EQ(percentChange(1612, 1332), std::string("+21 %"));
	CHECK_EQ(percentChange(50, 100), std::string("\xe2\x88\x92"
						     "50 %"));
	CHECK_EQ(percentChange(10, 0), std::string());

	CHECK_EQ(boxArtUrl("https://static-cdn.jtvnw.net/ttv-boxart/516575-{width}x{height}.jpg", 72, 96),
		 std::string("https://static-cdn.jtvnw.net/ttv-boxart/516575-72x96.jpg"));

	TEST_MAIN_END();
}
