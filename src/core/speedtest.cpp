// SPDX-License-Identifier: GPL-2.0-or-later
#include "speedtest.hpp"
#include "quality.hpp"
#include "url.hpp"

#include <algorithm>

namespace blufox {

bool isTwitchIngest(std::string_view serverUrl)
{
	const ParsedUrl u = parseUrl(serverUrl);
	if (!u.ok || (u.scheme != "rtmp" && u.scheme != "rtmps"))
		return false;
	if (!u.query.empty() || u.path.find('{') != std::string::npos)
		return false;
	return hostMatchesPattern(u.host, "*.twitch.tv") || hostMatchesPattern(u.host, "*.contribute.live-video.net") ||
	       hostMatchesPattern(u.host, "*.global-contribute.live-video.net");
}

std::string bandwidthTestKey(std::string_view key)
{
	while (!key.empty() && (key.front() == ' ' || key.front() == '\t'))
		key.remove_prefix(1);
	while (!key.empty() && (key.back() == ' ' || key.back() == '\t' || key.back() == '\r' || key.back() == '\n'))
		key.remove_suffix(1);
	if (key.empty())
		return std::string();
	// A key that already carries the flag is used as it is.
	if (key.find("bandwidthtest=true") != std::string_view::npos)
		return std::string(key);
	std::string out(key);
	out += key.find('?') == std::string_view::npos ? "?" : "&";
	out += "bandwidthtest=true";
	return out;
}

int speedTestTargetKbps(int plannedTotalKbps)
{
	const long long planned = plannedTotalKbps > 0 ? plannedTotalKbps : 0;
	const long long withRoom = planned + planned / 2; // 50 % above the plan
	return static_cast<int>(std::clamp<long long>(withRoom, kSpeedTestMinKbps, kSpeedTestMaxKbps));
}

SpeedTestSource pickSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block)
{
	block = SpeedTestBlock::None;
	if (!plan.mainIsTwitch && !plan.destinationIsTwitch) {
		block = SpeedTestBlock::NoTwitch;
		return SpeedTestSource::None;
	}
	if (plan.anythingLive) {
		block = SpeedTestBlock::Live;
		return SpeedTestSource::None;
	}
	if (plan.mainIsTwitch && isTwitchIngest(plan.mainServer))
		return SpeedTestSource::MainStream;
	if (plan.destinationIsTwitch && isTwitchIngest(plan.destinationServer))
		return SpeedTestSource::Destination;
	block = SpeedTestBlock::NotTwitchHost;
	return SpeedTestSource::None;
}

SpeedResult evaluateSpeedTest(const std::vector<SpeedSample> &samples)
{
	SpeedResult result;
	const long long warmupMs = kSpeedTestWarmupSeconds * 1000LL;
	const SpeedSample *first = nullptr;
	const SpeedSample *last = nullptr;
	double congestionSum = 0.0;
	int congestionCount = 0;
	for (const SpeedSample &s : samples) {
		if (s.ms < warmupMs)
			continue;
		if (!first)
			first = &s;
		last = &s;
		congestionSum += s.congestion;
		++congestionCount;
	}
	// At least 5 seconds of readings after the warm-up.
	if (!first || !last || last->ms - first->ms < 5000 || last->bytes < first->bytes)
		return result;
	const double seconds = static_cast<double>(last->ms - first->ms) / 1000.0;
	const double kbps = static_cast<double>(last->bytes - first->bytes) * 8.0 / 1000.0 / seconds;
	result.measuredKbps = static_cast<int>(kbps);

	const int frames = last->totalFrames - first->totalFrames;
	const int dropped = last->droppedFrames - first->droppedFrames;
	const bool drops = frames > 0 && dropped * 100 > frames; // more than 1 %
	const bool congested = congestionCount > 0 && congestionSum / congestionCount > 0.25;
	// Without drops or congestion the line carried everything the test sent,
	// so the upload is at least that fast (it may well be faster).
	result.verdict = (drops || congested) ? SpeedVerdict::Limited : SpeedVerdict::AtLeast;
	result.suggestedUploadKbps = (result.measuredKbps / 100) * 100;
	if (result.measuredKbps <= 0)
		result.verdict = SpeedVerdict::Failed;
	return result;
}

SpeedMessage speedTestMessage(const SpeedResult &result, int neededKbps)
{
	if (result.verdict == SpeedVerdict::Failed || result.measuredKbps <= 0)
		return SpeedMessage::None;
	if (result.verdict == SpeedVerdict::AtLeast) {
		// The line carried everything the test sent. If that was at least
		// what the platforms need, they fit; if the test sent less, it shows
		// nothing about them either way.
		return uploadVerdict(neededKbps, result.measuredKbps, UploadBound::AtLeast) == UploadVerdict::Ok
			       ? SpeedMessage::Handled
			       : SpeedMessage::NotShown;
	}
	switch (uploadVerdict(neededKbps, result.measuredKbps, UploadBound::Measured)) {
	case UploadVerdict::Ok:
	case UploadVerdict::Unknown:
		return SpeedMessage::Fits;
	case UploadVerdict::Tight:
		return SpeedMessage::Tight;
	case UploadVerdict::TooLow:
		break;
	}
	return SpeedMessage::TooSlow;
}

} // namespace blufox
