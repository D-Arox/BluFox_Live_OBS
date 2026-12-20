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

std::vector<int> speedTestLadder(int plannedTotalKbps)
{
	auto roundUp = [](long long kbps) {
		return (kbps + 499) / 500 * 500;
	};
	long long rate =
		std::clamp<long long>(roundUp(std::max(0, plannedTotalKbps)), kSpeedTestMinKbps, kSpeedTestCeilingKbps);
	std::vector<int> ladder;
	for (;;) {
		ladder.push_back(static_cast<int>(rate));
		if (rate >= kSpeedTestCeilingKbps)
			break;
		rate = std::min<long long>(roundUp(rate + rate / 2), kSpeedTestCeilingKbps);
	}
	return ladder;
}

long long speedTestStepEndMs(size_t index)
{
	return (kSpeedTestWarmupSeconds + kSpeedTestFirstStepSeconds) * 1000LL +
	       static_cast<long long>(index) * kSpeedTestStepSeconds * 1000LL;
}

long long speedTestDurationMs(size_t steps)
{
	return steps == 0 ? 0 : speedTestStepEndMs(steps - 1);
}

SpeedTestSource pickTwitchSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block)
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

SpeedTestSource pickSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block)
{
	if (!plan.blufoxSignedIn)
		return pickTwitchSpeedTestSource(plan, block);
	block = SpeedTestBlock::None;
	if (plan.anythingLive) {
		block = SpeedTestBlock::Live;
		return SpeedTestSource::None;
	}
	return SpeedTestSource::BluFox;
}

std::vector<SpeedStep> speedTestSteps(const std::vector<SpeedSample> &samples)
{
	std::vector<SpeedStep> steps;
	const long long warmupMs = kSpeedTestWarmupSeconds * 1000LL;
	size_t begin = 0;
	while (begin < samples.size()) {
		size_t end = begin; // one past the step's last reading
		while (end < samples.size() && samples[end].targetKbps == samples[begin].targetKbps)
			++end;
		SpeedStep step;
		step.targetKbps = samples[begin].targetKbps;
		// The first step is measured after the warm-up; a later one from half
		// a second after the step up (the reading before it is the switch).
		const SpeedSample *switchAt = begin > 0 ? &samples[begin - 1] : nullptr;
		const long long fromMs = std::max(warmupMs, switchAt ? switchAt->ms + kSpeedTestSettleMs : 0LL);
		const SpeedSample *first = nullptr;
		if (switchAt && switchAt->ms >= fromMs)
			first = switchAt;
		double congestionSum = 0.0;
		int congestionCount = 0;
		for (size_t i = begin; i < end; ++i) {
			const SpeedSample &s = samples[i];
			if (s.ms < fromMs)
				continue;
			if (!first)
				first = &s;
			congestionSum += s.congestion;
			++congestionCount;
		}
		const SpeedSample &last = samples[end - 1];
		if (first && last.ms > first->ms && last.bytes >= first->bytes) {
			step.windowMs = last.ms - first->ms;
			const double seconds = static_cast<double>(step.windowMs) / 1000.0;
			step.carriedKbps = static_cast<int>(static_cast<double>(last.bytes - first->bytes) * 8.0 /
							    1000.0 / seconds);
			const int frames = last.totalFrames - first->totalFrames;
			const int dropped = last.droppedFrames - first->droppedFrames;
			step.drops = frames > 0 && dropped * 100 > frames; // more than 1 %
			step.congested = congestionCount > 0 && congestionSum / congestionCount > 0.25;
		}
		steps.push_back(step);
		begin = end;
	}
	return steps;
}

bool speedTestShouldStepUp(const SpeedStep &step)
{
	return step.clean() && step.targetKbps > 0 &&
	       static_cast<long long>(step.carriedKbps) * 100 >= static_cast<long long>(step.targetKbps) * 80;
}

SpeedResult evaluateSpeedTest(const std::vector<SpeedSample> &samples)
{
	return evaluateSpeedSteps(speedTestSteps(samples));
}

SpeedResult evaluateSpeedSteps(const std::vector<SpeedStep> &steps)
{
	SpeedResult result;
	long long measuredMs = 0;
	int best = 0;
	int topCleanTarget = 0;
	bool limited = false;
	int limitedKbps = 0;
	for (const SpeedStep &step : steps) {
		if (step.windowMs <= 0)
			continue;
		measuredMs += step.windowMs;
		++result.stepsRun;
		if (!step.clean()) {
			// Drops or congestion: this is about where the line ends.
			// Higher steps (there should be none) say nothing more.
			limited = true;
			limitedKbps = step.carriedKbps;
			break;
		}
		best = std::max(best, step.carriedKbps);
		topCleanTarget = std::max(topCleanTarget, step.targetKbps);
	}
	// At least 5 seconds of readings after the warm-up.
	if (measuredMs < 5000)
		return SpeedResult();
	result.measuredKbps = limited ? std::max(best, limitedKbps) : best;
	if (result.measuredKbps <= 0)
		return SpeedResult();
	// Without drops or congestion the line carried everything the test sent,
	// so the upload is at least that fast (it may well be faster).
	result.verdict = limited ? SpeedVerdict::Limited : SpeedVerdict::AtLeast;
	result.reachedCeiling = !limited && topCleanTarget >= kSpeedTestCeilingKbps;
	result.suggestedUploadKbps = (result.measuredKbps / 100) * 100;
	return result;
}

void applyServerTimings(std::vector<SpeedStep> &steps, const std::vector<ServerStep> &server)
{
	for (const ServerStep &s : server) {
		if (s.step < 0 || static_cast<size_t>(s.step) >= steps.size() || s.kbps <= 0)
			continue;
		SpeedStep &step = steps[static_cast<size_t>(s.step)];
		if (step.windowMs <= 0)
			continue;
		const long long client = step.carriedKbps;
		if (static_cast<long long>(s.kbps) * 100 < static_cast<long long>(step.targetKbps) * 80 &&
		    static_cast<long long>(s.kbps) * 100 < client * 85)
			step.congested = true;
		step.carriedKbps = std::min(step.carriedKbps, s.kbps);
	}
}

long long speedTestChunkBytes(int kbps, long long serverMaxBytes)
{
	const long long cap = serverMaxBytes > 0 ? serverMaxBytes : 4LL * 1024 * 1024;
	const long long halfSecond = static_cast<long long>(std::max(0, kbps)) * 1000 / 8 / 2;
	return std::clamp<long long>(halfSecond, std::min<long long>(64 * 1024, cap), cap);
}

void SpeedPacer::setRate(int kbps)
{
	kbps_ = std::max(0, kbps);
}

void SpeedPacer::advance(long long nowMs)
{
	if (lastMs_ < 0 || nowMs < lastMs_) {
		lastMs_ = nowMs;
		return;
	}
	const double seconds = static_cast<double>(nowMs - lastMs_) / 1000.0;
	lastMs_ = nowMs;
	const double bytesPerSecond = kbps_ * 1000.0 / 8.0;
	frames_ += seconds * kFps;
	ready_ += seconds * bytesPerSecond;
	const double cap = bytesPerSecond * kDropAfterSeconds;
	if (ready_ > cap && bytesPerSecond > 0) {
		// Waited too long: dropped, counted in frames of this rate.
		dropped_ += (ready_ - cap) / (bytesPerSecond / kFps);
		ready_ = cap;
	}
}

long long SpeedPacer::take(long long want)
{
	if (want <= 0 || ready_ < 1.0)
		return 0;
	const long long n = std::min<long long>(want, static_cast<long long>(ready_));
	ready_ -= static_cast<double>(n);
	sent_ += static_cast<unsigned long long>(n);
	return n;
}

double SpeedPacer::congestion() const
{
	const double cap = kbps_ * 1000.0 / 8.0 * kDropAfterSeconds;
	return cap > 0 ? std::clamp(ready_ / cap, 0.0, 1.0) : 0.0;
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
