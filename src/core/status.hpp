// SPDX-License-Identifier: GPL-2.0-or-later
// Per-output state and the choice of the one banner the dock shows.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace blufox {

enum class OutputState { Off, Starting, Live, Reconnecting, Stopping, Error };

// The problems the dock can show, most important first. Only one banner is
// shown at a time: the one with the lowest value.
enum class IssueKind {
	OutputError,           // an output stopped with an error
	KeepsReconnecting,     // 3+ reconnects within 10 minutes
	UploadTooLow,          // estimate above the upload, or the output is congested
	CombinedChatInScene,   // combined chat overlay visible while Twitch is live
	TwitchNotBest,         // another platform looks better than Twitch
	TwitchAboveGuidelines, // OBS's own Twitch stream is above Twitch's guidelines (e.g. 1440p60)
	BluFoxSignedOut,       // the token was revoked or expired
	UpdateAvailable,       // a newer release exists
};

struct Issue {
	IssueKind kind = IssueKind::UpdateAvailable;
	std::string subject; // e.g. the destination's id or name
};

std::optional<Issue> pickBanner(const std::vector<Issue> &issues);

// Counts reconnects in a sliding window.
class ReconnectTracker {
public:
	explicit ReconnectTracker(int64_t windowSeconds = 600, int threshold = 3)
		: window_(windowSeconds),
		  threshold_(threshold)
	{
	}
	void record(int64_t nowSeconds);
	void reset() { events_.clear(); }
	int count(int64_t nowSeconds);
	bool keepsReconnecting(int64_t nowSeconds) { return count(nowSeconds) >= threshold_; }

private:
	int64_t window_;
	int threshold_;
	std::deque<int64_t> events_;
};

// "1:42:10" or "12:05".
std::string formatDuration(int64_t seconds);

// The dock's live clock: always hours, minutes and seconds ("0:00:02",
// "1:42:10", "10:42:10"), so the big number never changes width class.
std::string formatClock(int64_t seconds);

} // namespace blufox
