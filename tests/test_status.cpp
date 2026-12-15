// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "status.hpp"

using namespace blufox;

int main()
{
	CHECK(!pickBanner({}).has_value());
	auto b = pickBanner({{IssueKind::UpdateAvailable, ""},
			     {IssueKind::TwitchNotBest, "youtube"},
			     {IssueKind::KeepsReconnecting, "kick"},
			     {IssueKind::UploadTooLow, ""}});
	CHECK(b.has_value() && b->kind == IssueKind::KeepsReconnecting && b->subject == "kick");
	// OBS's Twitch stream above Twitch's guidelines: after the Twitch-first
	// note, before the sign-in and update notes.
	b = pickBanner({{IssueKind::UpdateAvailable, ""},
			{IssueKind::BluFoxSignedOut, ""},
			{IssueKind::TwitchAboveGuidelines, ""}});
	CHECK(b.has_value() && b->kind == IssueKind::TwitchAboveGuidelines);
	b = pickBanner({{IssueKind::TwitchAboveGuidelines, ""}, {IssueKind::TwitchNotBest, "youtube"}});
	CHECK(b.has_value() && b->kind == IssueKind::TwitchNotBest);

	ReconnectTracker t(600, 3);
	t.record(0);
	t.record(100);
	CHECK(!t.keepsReconnecting(100));
	t.record(200);
	CHECK(t.keepsReconnecting(200));
	CHECK(!t.keepsReconnecting(601)); // the first one is out of the window
	t.reset();
	CHECK_EQ(t.count(700), 0);

	CHECK_EQ(formatDuration(6130), std::string("1:42:10"));
	CHECK_EQ(formatDuration(725), std::string("12:05"));
	CHECK_EQ(formatDuration(-5), std::string("0:00"));
	CHECK_EQ(formatClock(2), std::string("0:00:02"));
	CHECK_EQ(formatClock(6130), std::string("1:42:10"));
	CHECK_EQ(formatClock(38530), std::string("10:42:10"));
	CHECK_EQ(formatClock(-1), std::string("0:00:00"));

	TEST_MAIN_END();
}
