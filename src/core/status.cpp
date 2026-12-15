// SPDX-License-Identifier: GPL-2.0-or-later
#include "status.hpp"

#include <algorithm>
#include <cstdio>

namespace blufox {

std::optional<Issue> pickBanner(const std::vector<Issue> &issues)
{
	if (issues.empty())
		return std::nullopt;
	return *std::min_element(issues.begin(), issues.end(), [](const Issue &a, const Issue &b) {
		return static_cast<int>(a.kind) < static_cast<int>(b.kind);
	});
}

void ReconnectTracker::record(int64_t nowSeconds)
{
	events_.push_back(nowSeconds);
	count(nowSeconds);
}

int ReconnectTracker::count(int64_t nowSeconds)
{
	while (!events_.empty() && nowSeconds - events_.front() >= window_)
		events_.pop_front();
	return static_cast<int>(events_.size());
}

std::string formatDuration(int64_t seconds)
{
	if (seconds < 0)
		seconds = 0;
	const long long h = seconds / 3600;
	const long long m = (seconds % 3600) / 60;
	const long long s = seconds % 60;
	char buf[32];
	if (h > 0)
		std::snprintf(buf, sizeof(buf), "%lld:%02lld:%02lld", h, m, s);
	else
		std::snprintf(buf, sizeof(buf), "%lld:%02lld", m, s);
	return buf;
}

std::string formatClock(int64_t seconds)
{
	if (seconds < 0)
		seconds = 0;
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%lld:%02lld:%02lld", static_cast<long long>(seconds / 3600),
		      static_cast<long long>((seconds % 3600) / 60), static_cast<long long>(seconds % 60));
	return buf;
}

} // namespace blufox
