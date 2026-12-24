// SPDX-License-Identifier: GPL-2.0-or-later
#include "health.hpp"

#include <cstdio>

namespace blufox {

void BitrateMeter::add(uint64_t totalBytes, int64_t nowMs)
{
	if (!samples_.empty() && (totalBytes < samples_.back().bytes || nowMs < samples_.back().ms))
		samples_.clear();
	samples_.push_back({totalBytes, nowMs});
	while (samples_.size() > 2 && nowMs - samples_[1].ms >= window_)
		samples_.pop_front();
}

int BitrateMeter::kbps() const
{
	if (samples_.size() < 2)
		return -1;
	const Sample &a = samples_.front();
	const Sample &b = samples_.back();
	const int64_t ms = b.ms - a.ms;
	if (ms < 1000)
		return -1;
	const double bits = double(b.bytes - a.bytes) * 8.0;
	return int(bits / double(ms) + 0.5); // bits per ms = kbit/s
}

HealthTone outputHealth(const OutputHealthInput &in)
{
	if (in.reconnecting)
		return HealthTone::Bad;
	if (in.totalRecent > 0) {
		const double share = double(in.droppedRecent) / double(in.totalRecent);
		if (share >= 0.05)
			return HealthTone::Bad;
	}
	if (in.droppedRecent > 0 || in.congestion > 0.25f)
		return HealthTone::Warn;
	if (in.kbps >= 0 && in.wantedKbps > 0 && in.kbps < in.wantedKbps / 2)
		return HealthTone::Warn;
	return HealthTone::Ok;
}

HealthTone cpuHealth(double percent)
{
	if (percent >= 90.0)
		return HealthTone::Bad;
	if (percent >= 75.0)
		return HealthTone::Warn;
	return HealthTone::Ok;
}

std::string formatBitrate(int kbps)
{
	if (kbps < 0)
		return std::string();
	char buf[32];
	if (kbps >= 1000)
		std::snprintf(buf, sizeof buf, "%.1f Mb/s", double(kbps) / 1000.0);
	else
		std::snprintf(buf, sizeof buf, "%d kb/s", kbps);
	return buf;
}

} // namespace blufox
