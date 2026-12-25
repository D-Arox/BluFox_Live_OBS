// SPDX-License-Identifier: GPL-2.0-or-later
// The alert queue and the events as the dock shows them (Activity tab, the
// moment card, the after-stream recap). The shapes follow BluFox's alert
// queue (LiveQueueView, see docs/API.md "Alert queue"); the JSON is read in
// net/live_service.cpp. Pure C++17, unit tested.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace blufox {

enum class AlertKind { Follow, Sub, Resub, Gift, Raid, Cheer, Points, SuperChat, Tip, Unknown };
enum class AlertPlatform { Twitch, YouTube, Kofi, Unknown };

AlertKind parseAlertKind(const std::string &s);
AlertPlatform parseAlertPlatform(const std::string &s);
const char *alertKindId(AlertKind k);

struct QueueEntry {
	std::string qid;
	std::string eventId;
	AlertKind kind = AlertKind::Unknown;
	AlertPlatform platform = AlertPlatform::Unknown;
	std::string userLogin;
	std::string userName;
	std::string label; // one line, e.g. "lanternfly raided with 42"
	// Only the fields the kind has; -1 / empty when missing.
	std::string tier;
	int months = -1;
	int viewers = -1;
	int bits = -1;
	int amount = -1;        // gift: how many subs
	std::string amountText; // "€5.00"
	std::string reward;
	std::string game; // the raider's category
	// Real Twitch raids: how often this channel raided before (BluFox's raid
	// history, the raid itself not counted) and when last; -1 / 0 unknown.
	int raidsBefore = -1;
	int64_t lastRaidAt = 0;
	std::string message;
	int64_t durationMs = 0;
	int64_t enqueuedAt = 0;
	int64_t startedAt = 0; // 0: not started
	int64_t endedAt = 0;
	int64_t etaMs = -1; // waiting: ms until it starts, -1 unknown (paused)
	bool test = false;
	bool replay = false;
};

struct QueueView {
	bool valid = false;
	int64_t rev = 0;
	int64_t serverNow = 0;
	int64_t receivedAt = 0; // local ms when this view arrived (clock difference)
	bool paused = false;
	bool brb = false;
	int obsOpen = 0;
	std::optional<QueueEntry> now;
	std::vector<QueueEntry> next;
	int waiting = 0;
	std::vector<QueueEntry> played; // newest first
};

// The Activity tab's filter pills.
enum class EventFilter { All, Follows, Subs, Bits, Raids, Tips };
bool matchesFilter(const QueueEntry &e, EventFilter f);

// Progress of what is playing, 0..1, corrected for the clock difference with
// the server. -1 when nothing plays.
double playingProgress(const QueueView &v, int64_t localNowMs);

// The events list: what is playing and what played (tests left out),
// newest first, without repeats of the same event (a replay shows once).
std::vector<QueueEntry> eventList(const QueueView &v, EventFilter f);

// The moment card: a real raid that is playing or waiting (the newest).
std::optional<QueueEntry> pickMoment(const QueueView &v);

// Thanking works for real events only (BluFox refuses tests).
bool canThank(const QueueEntry &e);

// The after-stream recap, counted while live from what the dock saw.
class StreamRecap {
public:
	void start(int64_t nowMs);
	void end(int64_t nowMs);
	void viewers(int count);
	// Events counted once (by event id), tests and replays never.
	void event(const QueueEntry &e);
	void marker(int64_t positionSeconds, const std::string &label);
	// A clip made while live, at nowMs.
	void clip(int64_t nowMs, const std::string &label);

	struct Moment {
		std::string kind; // "marker", "clip", "raid"
		std::string title;
		std::string detail;
		int64_t positionSeconds = 0;
	};

	bool active() const { return startedAt_ > 0 && endedAt_ == 0; }
	bool ended() const { return endedAt_ > 0; }
	int64_t startedAt() const { return startedAt_; }
	int64_t endedAt() const { return endedAt_; }
	int64_t seconds() const;
	int peakViewers() const { return peak_; }
	int follows() const { return follows_; }
	int subs() const { return subs_; }
	int bits() const { return bits_; }
	int tips() const { return tips_; }
	const std::vector<Moment> &moments() const { return moments_; }
	// When a moment happened (ms epoch), for posting highlights.
	int64_t momentAt(const Moment &m) const { return startedAt_ + m.positionSeconds * 1000; }

private:
	int64_t startedAt_ = 0;
	int64_t endedAt_ = 0;
	int peak_ = -1;
	int follows_ = 0;
	int subs_ = 0;
	int bits_ = 0;
	int tips_ = 0;
	std::vector<std::string> seen_;
	std::vector<Moment> moments_;
};

// "+21 %" (rounded), empty when there is nothing to compare with.
std::string percentChange(int now, int before);

// Twitch's box art link with its "{width}x{height}" filled in.
std::string boxArtUrl(const std::string &templ, int width, int height);

} // namespace blufox
