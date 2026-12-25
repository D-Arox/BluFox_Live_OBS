// SPDX-License-Identifier: GPL-2.0-or-later
#include "activity.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace blufox {

AlertKind parseAlertKind(const std::string &s)
{
	if (s == "follow")
		return AlertKind::Follow;
	if (s == "sub")
		return AlertKind::Sub;
	if (s == "resub")
		return AlertKind::Resub;
	if (s == "gift")
		return AlertKind::Gift;
	if (s == "raid")
		return AlertKind::Raid;
	if (s == "cheer")
		return AlertKind::Cheer;
	if (s == "points")
		return AlertKind::Points;
	if (s == "superchat")
		return AlertKind::SuperChat;
	if (s == "tip")
		return AlertKind::Tip;
	return AlertKind::Unknown;
}

AlertPlatform parseAlertPlatform(const std::string &s)
{
	if (s == "twitch")
		return AlertPlatform::Twitch;
	if (s == "youtube")
		return AlertPlatform::YouTube;
	if (s == "kofi")
		return AlertPlatform::Kofi;
	return AlertPlatform::Unknown;
}

const char *alertKindId(AlertKind k)
{
	switch (k) {
	case AlertKind::Follow:
		return "follow";
	case AlertKind::Sub:
		return "sub";
	case AlertKind::Resub:
		return "resub";
	case AlertKind::Gift:
		return "gift";
	case AlertKind::Raid:
		return "raid";
	case AlertKind::Cheer:
		return "cheer";
	case AlertKind::Points:
		return "points";
	case AlertKind::SuperChat:
		return "superchat";
	case AlertKind::Tip:
		return "tip";
	case AlertKind::Unknown:
		break;
	}
	return "unknown";
}

bool matchesFilter(const QueueEntry &e, EventFilter f)
{
	switch (f) {
	case EventFilter::All:
		return true;
	case EventFilter::Follows:
		return e.kind == AlertKind::Follow;
	case EventFilter::Subs:
		return e.kind == AlertKind::Sub || e.kind == AlertKind::Resub || e.kind == AlertKind::Gift;
	case EventFilter::Bits:
		return e.kind == AlertKind::Cheer;
	case EventFilter::Raids:
		return e.kind == AlertKind::Raid;
	case EventFilter::Tips:
		return e.kind == AlertKind::SuperChat || e.kind == AlertKind::Tip;
	}
	return false;
}

double playingProgress(const QueueView &v, int64_t localNowMs)
{
	if (!v.now || v.now->startedAt <= 0 || v.now->durationMs <= 0)
		return -1.0;
	// The server's clock now: its time when the view was made, plus what
	// passed here since it arrived.
	const int64_t serverNow = v.serverNow + (localNowMs - v.receivedAt);
	const double p = double(serverNow - v.now->startedAt) / double(v.now->durationMs);
	return std::clamp(p, 0.0, 1.0);
}

std::vector<QueueEntry> eventList(const QueueView &v, EventFilter f)
{
	std::vector<QueueEntry> out;
	std::vector<std::string> seen;
	auto add = [&](const QueueEntry &e) {
		if (e.test || !matchesFilter(e, f))
			return;
		if (std::find(seen.begin(), seen.end(), e.eventId) != seen.end())
			return;
		seen.push_back(e.eventId);
		out.push_back(e);
	};
	if (v.now)
		add(*v.now);
	for (const QueueEntry &e : v.played)
		add(e);
	return out;
}

std::optional<QueueEntry> pickMoment(const QueueView &v)
{
	if (v.now && v.now->kind == AlertKind::Raid && !v.now->test && !v.now->replay)
		return v.now;
	for (const QueueEntry &e : v.next)
		if (e.kind == AlertKind::Raid && !e.test && !e.replay)
			return e;
	return std::nullopt;
}

bool canThank(const QueueEntry &e)
{
	return !e.test && !e.qid.empty() && e.kind != AlertKind::Unknown;
}

void StreamRecap::start(int64_t nowMs)
{
	*this = StreamRecap();
	startedAt_ = nowMs;
}

void StreamRecap::end(int64_t nowMs)
{
	if (startedAt_ > 0 && endedAt_ == 0)
		endedAt_ = std::max(nowMs, startedAt_);
}

void StreamRecap::viewers(int count)
{
	if (active() && count > peak_)
		peak_ = count;
}

void StreamRecap::event(const QueueEntry &e)
{
	if (!active() || e.test || e.replay || e.eventId.empty())
		return;
	if (e.enqueuedAt > 0 && e.enqueuedAt < startedAt_)
		return;
	if (std::find(seen_.begin(), seen_.end(), e.eventId) != seen_.end())
		return;
	seen_.push_back(e.eventId);
	switch (e.kind) {
	case AlertKind::Follow:
		++follows_;
		break;
	case AlertKind::Sub:
	case AlertKind::Resub:
		++subs_;
		break;
	case AlertKind::Gift:
		// Every gifted sub is a new sub ("amount" is how many).
		subs_ += std::max(1, e.amount);
		break;
	case AlertKind::Cheer:
		bits_ += std::max(0, e.bits);
		break;
	case AlertKind::SuperChat:
	case AlertKind::Tip:
		++tips_;
		break;
	case AlertKind::Raid: {
		Moment m;
		m.kind = "raid";
		m.title = e.userName;
		m.detail = e.viewers >= 0 ? std::to_string(e.viewers) : std::string();
		m.positionSeconds = e.enqueuedAt > startedAt_ ? (e.enqueuedAt - startedAt_) / 1000 : 0;
		moments_.push_back(m);
		break;
	}
	case AlertKind::Points:
	case AlertKind::Unknown:
		break;
	}
}

void StreamRecap::marker(int64_t positionSeconds, const std::string &label)
{
	if (!active())
		return;
	Moment m;
	m.kind = "marker";
	m.title = label;
	m.positionSeconds = std::max<int64_t>(0, positionSeconds);
	moments_.push_back(m);
}

void StreamRecap::clip(int64_t nowMs, const std::string &label)
{
	if (!active())
		return;
	Moment m;
	m.kind = "clip";
	m.title = label;
	m.positionSeconds = nowMs > startedAt_ ? (nowMs - startedAt_) / 1000 : 0;
	moments_.push_back(m);
}

int64_t StreamRecap::seconds() const
{
	if (startedAt_ <= 0)
		return 0;
	const int64_t end = endedAt_ > 0 ? endedAt_ : startedAt_;
	return (end - startedAt_) / 1000;
}

std::string percentChange(int now, int before)
{
	if (now < 0 || before <= 0)
		return std::string();
	const double p = (double(now) - double(before)) * 100.0 / double(before);
	const long r = std::lround(p);
	char buf[32];
	std::snprintf(buf, sizeof buf, "%s%ld %%", r > 0 ? "+" : (r < 0 ? "\xe2\x88\x92" : "\xc2\xb1"), r < 0 ? -r : r);
	return buf;
}

std::string boxArtUrl(const std::string &templ, int width, int height)
{
	std::string out = templ;
	const std::string w = "{width}", h = "{height}";
	size_t at;
	while ((at = out.find(w)) != std::string::npos)
		out.replace(at, w.size(), std::to_string(width));
	while ((at = out.find(h)) != std::string::npos)
		out.replace(at, h.size(), std::to_string(height));
	return out;
}

} // namespace blufox
