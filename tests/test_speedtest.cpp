// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "speedtest.hpp"

#include <algorithm>
#include <vector>

using namespace blufox;

// Readings every 500 ms at 'kbps', with 'dropEvery' (0: none) and congestion.
static std::vector<SpeedSample> run(int kbps, int seconds, int droppedPerSecond = 0, double congestion = 0.0)
{
	std::vector<SpeedSample> out;
	for (int i = 0; i <= seconds * 2; ++i) {
		SpeedSample s;
		s.ms = i * 500LL;
		s.bytes = static_cast<unsigned long long>(kbps) * 1000ULL / 8ULL * static_cast<unsigned long long>(i) /
			  2ULL;
		s.totalFrames = i * 15;
		s.droppedFrames = i * droppedPerSecond / 2;
		s.congestion = congestion;
		out.push_back(s);
	}
	return out;
}

// A ramp like the plugin runs it: readings every 500 ms, each step at its
// rate. 'lineKbps' is what the line carries: above it the test sees drops
// and congestion and gets only the line's rate through. 'encoderKbps' is the
// most the encoder makes (0: whatever is asked). The ramp stops like the
// plugin does: after the first step it should not step up from.
struct Ramp {
	std::vector<SpeedSample> samples;
	size_t steps = 0;
};

static Ramp ramp(int plannedKbps, int lineKbps, int encoderKbps = 0, double congestionWhenFull = 0.8)
{
	Ramp r;
	const std::vector<int> ladder = speedTestLadder(plannedKbps);
	SpeedSample s;
	double bytes = 0.0;
	double dropped = 0.0;
	size_t step = 0;
	for (long long ms = 500;; ms += 500) {
		const int target = ladder[step];
		const int sent = encoderKbps > 0 ? std::min(target, encoderKbps) : target;
		const bool full = sent > lineKbps;
		const int through = full ? lineKbps : sent;
		bytes += through * 1000.0 / 8.0 / 2.0;
		if (full)
			dropped += 15.0 * 0.2; // a fifth of the frames
		s.ms = ms;
		s.bytes = static_cast<unsigned long long>(bytes);
		s.totalFrames = static_cast<int>(ms * 60 / 1000);
		s.droppedFrames = static_cast<int>(dropped);
		s.congestion = full ? congestionWhenFull : 0.0;
		s.targetKbps = target;
		r.samples.push_back(s);
		if (ms < speedTestStepEndMs(step))
			continue;
		const std::vector<SpeedStep> steps = speedTestSteps(r.samples);
		if (step + 1 >= ladder.size() || !speedTestShouldStepUp(steps.back()))
			break;
		++step;
	}
	r.steps = step + 1;
	return r;
}

int main()
{
	// Only Twitch's own ingest servers
	CHECK(isTwitchIngest("rtmp://live.twitch.tv/app"));
	CHECK(isTwitchIngest("rtmps://live.twitch.tv:443/app"));
	CHECK(isTwitchIngest("rtmp://fra05.contribute.live-video.net/app"));
	CHECK(isTwitchIngest("rtmps://ingest.global-contribute.live-video.net/app"));
	CHECK(!isTwitchIngest("rtmps://a.rtmp.youtube.com/live2"));
	CHECK(!isTwitchIngest("rtmps://fa723fc1b171.global-contribute.live-video.net.evil.example/app"));
	CHECK(!isTwitchIngest("rtmp://twitch.tv.evil.example/app"));
	CHECK(!isTwitchIngest("https://live.twitch.tv/app"));
	CHECK(!isTwitchIngest("rtmp://live.twitch.tv/app/{stream_key}"));
	CHECK(!isTwitchIngest("rtmp://live.twitch.tv/app?x=1"));
	CHECK(!isTwitchIngest("rtmp://user@live.twitch.tv/app"));
	CHECK(!isTwitchIngest("auto"));
	CHECK(!isTwitchIngest(""));

	// Bandwidth test mode on the key
	CHECK_EQ(bandwidthTestKey("live_123_abc"), std::string("live_123_abc?bandwidthtest=true"));
	CHECK_EQ(bandwidthTestKey(" live_123_abc \n"), std::string("live_123_abc?bandwidthtest=true"));
	CHECK_EQ(bandwidthTestKey("live_1?x=y"), std::string("live_1?x=y&bandwidthtest=true"));
	CHECK_EQ(bandwidthTestKey("live_1?bandwidthtest=true"), std::string("live_1?bandwidthtest=true"));
	CHECK(bandwidthTestKey("").empty());
	CHECK(bandwidthTestKey("   ").empty());

	// The ramp: from what the platforms need (at least 6 Mbit/s), up by half
	// each step, the last step exactly the ceiling
	CHECK(speedTestLadder(0) == std::vector<int>({6000, 9000, 13500, 20500, 31000, 46500, 50000}));
	CHECK(speedTestLadder(-5) == speedTestLadder(0));
	CHECK(speedTestLadder(3000) == speedTestLadder(0)); // below the minimum
	CHECK(speedTestLadder(18400) == std::vector<int>({18500, 28000, 42000, 50000}));
	CHECK(speedTestLadder(5320).front() == 6000);
	CHECK(speedTestLadder(6001).front() == 6500); // rounded up, never below the plan
	CHECK(speedTestLadder(50000) == std::vector<int>({50000}));
	CHECK(speedTestLadder(90000) == std::vector<int>({50000}));
	CHECK_EQ(kSpeedTestCeilingKbps, 50000);
	for (int planned : {0, 5800, 12000, 18400, 33000, 49999}) {
		const std::vector<int> ladder = speedTestLadder(planned);
		CHECK(!ladder.empty() && ladder.back() == kSpeedTestCeilingKbps);
		CHECK(ladder.front() >= planned && ladder.front() >= kSpeedTestMinKbps);
		for (size_t i = 1; i < ladder.size(); ++i)
			CHECK(ladder[i] > ladder[i - 1] && ladder[i] * 2 <= ladder[i - 1] * 3 + 1000);
		// The whole test stays at 30 seconds or less
		CHECK(speedTestDurationMs(ladder.size()) <= 30000);
	}
	// Step times: warm-up and the first step, then 3 seconds each
	CHECK_EQ(speedTestStepEndMs(0), 8000LL);
	CHECK_EQ(speedTestStepEndMs(1), 11000LL);
	CHECK_EQ(speedTestDurationMs(speedTestLadder(0).size()), 26000LL);
	CHECK_EQ(speedTestDurationMs(1), 8000LL);
	CHECK_EQ(speedTestDurationMs(0), 0LL);

	// What to test against, and why not
	SpeedTestBlock block = SpeedTestBlock::None;
	SpeedTestPlan plan;
	CHECK(pickSpeedTestSource(plan, block) == SpeedTestSource::None && block == SpeedTestBlock::NoTwitch);
	plan.mainIsTwitch = true;
	plan.mainServer = "rtmp://live.twitch.tv/app";
	CHECK(pickSpeedTestSource(plan, block) == SpeedTestSource::MainStream && block == SpeedTestBlock::None);
	plan.anythingLive = true; // the same key would end the running stream
	CHECK(pickSpeedTestSource(plan, block) == SpeedTestSource::None && block == SpeedTestBlock::Live);
	plan.anythingLive = false;
	plan.mainServer = "rtmp://my-relay.example/app"; // a relay: would be a real stream
	CHECK(pickSpeedTestSource(plan, block) == SpeedTestSource::None && block == SpeedTestBlock::NotTwitchHost);
	plan.destinationIsTwitch = true;
	plan.destinationServer = "rtmp://live.twitch.tv/app";
	CHECK(pickSpeedTestSource(plan, block) == SpeedTestSource::Destination && block == SpeedTestBlock::None);

	// A clean run: the line carried everything, so the upload is at least that
	const SpeedResult clean = evaluateSpeedTest(run(12000, 15));
	CHECK(clean.verdict == SpeedVerdict::AtLeast);
	CHECK(clean.measuredKbps >= 11900 && clean.measuredKbps <= 12100);
	CHECK_EQ(clean.suggestedUploadKbps % 100, 0);
	CHECK(clean.suggestedUploadKbps <= clean.measuredKbps);

	// Dropped frames or congestion: the upload is the limit
	const SpeedResult drops = evaluateSpeedTest(run(4200, 15, 2));
	CHECK(drops.verdict == SpeedVerdict::Limited);
	CHECK(drops.measuredKbps >= 4100 && drops.measuredKbps <= 4300);
	CHECK(evaluateSpeedTest(run(4200, 15, 0, 0.6)).verdict == SpeedVerdict::Limited);
	CHECK(evaluateSpeedTest(run(4200, 15, 0, 0.1)).verdict == SpeedVerdict::AtLeast);

	// Too short (the connection dropped early) or nothing sent: no result
	CHECK(evaluateSpeedTest(run(12000, 6)).verdict == SpeedVerdict::Failed);
	CHECK(evaluateSpeedTest(run(0, 15)).verdict == SpeedVerdict::Failed);
	CHECK(evaluateSpeedTest({}).verdict == SpeedVerdict::Failed);

	// The ramp. A line faster than the ceiling: every step clean, the test
	// stops at 50 Mbit/s and says "at least 50"
	{
		const Ramp r = ramp(0, 300000);
		CHECK_EQ(r.steps, speedTestLadder(0).size());
		CHECK(r.samples.back().ms <= 30000);
		const SpeedResult res = evaluateSpeedTest(r.samples);
		CHECK(res.verdict == SpeedVerdict::AtLeast);
		CHECK(res.reachedCeiling);
		CHECK(res.measuredKbps >= 49000 && res.measuredKbps <= 51000);
		CHECK_EQ(res.stepsRun, static_cast<int>(r.steps));
		CHECK(res.suggestedUploadKbps <= res.measuredKbps && res.suggestedUploadKbps % 100 == 0);
	}
	// A 23 Mbit/s line: clean at 6, 9, 13.5 and 20.5, frames dropped at 31.
	// The test stops there and reports about 23, the line's limit
	{
		const Ramp r = ramp(0, 23000);
		CHECK_EQ(r.steps, 5u);
		const std::vector<SpeedStep> steps = speedTestSteps(r.samples);
		CHECK_EQ(steps.size(), 5u);
		for (size_t i = 0; i < 4; ++i)
			CHECK(steps[i].clean());
		CHECK(steps[4].drops && steps[4].congested && !steps[4].clean());
		CHECK(steps[3].carriedKbps >= 20000 && steps[3].carriedKbps <= 21000);
		const SpeedResult res = evaluateSpeedTest(r.samples);
		CHECK(res.verdict == SpeedVerdict::Limited);
		CHECK(!res.reachedCeiling);
		CHECK(res.measuredKbps >= 22500 && res.measuredKbps <= 23500);
		// 18.4 Mbit/s for Twitch and YouTube together: fits (80 %), but
		// tight. 12 Mbit/s: fits with room.
		CHECK(speedTestMessage(res, 18400) == SpeedMessage::Tight);
		CHECK(speedTestMessage(res, 12000) == SpeedMessage::Fits);
	}
	// Drops at a step without congestion still end the ramp there
	{
		const Ramp r = ramp(0, 16000, 0, 0.0);
		const SpeedResult res = evaluateSpeedTest(r.samples);
		CHECK_EQ(r.steps, 4u); // 6, 9, 13.5 clean; 20.5 dropped frames
		CHECK(res.verdict == SpeedVerdict::Limited);
		CHECK(res.measuredKbps >= 15500 && res.measuredKbps <= 16500);
	}
	// Congestion alone (no drops yet) ends it too
	{
		std::vector<SpeedSample> samples = ramp(0, 300000).samples;
		for (SpeedSample &s : samples)
			if (s.targetKbps == 20500)
				s.congestion = 0.5;
		const std::vector<SpeedStep> steps = speedTestSteps(samples);
		CHECK(steps[3].congested && !steps[3].drops && !speedTestShouldStepUp(steps[3]));
		const SpeedResult res = evaluateSpeedTest(samples);
		CHECK(res.verdict == SpeedVerdict::Limited);
		CHECK(res.measuredKbps >= 20000 && res.measuredKbps <= 21000);
		CHECK_EQ(res.stepsRun, 4); // the steps after it say nothing more
	}
	// A line slower than the first step: limited in the first step, which
	// alone is long enough to measure
	{
		const Ramp r = ramp(18400, 9000);
		CHECK_EQ(r.steps, 1u);
		const SpeedResult res = evaluateSpeedTest(r.samples);
		CHECK(res.verdict == SpeedVerdict::Limited);
		CHECK(res.measuredKbps >= 8800 && res.measuredKbps <= 9200);
		CHECK(speedTestMessage(res, 18400) == SpeedMessage::TooSlow);
	}
	// The encoder can't make more than 10 Mbit/s (the line could): the ramp
	// stops, the result is a lower bound, never "too slow"
	{
		const Ramp r = ramp(0, 300000, 10000);
		CHECK_EQ(r.steps, 3u); // 6, 9 clean; 13.5 sent only 10: no point going on
		const SpeedResult res = evaluateSpeedTest(r.samples);
		CHECK(res.verdict == SpeedVerdict::AtLeast);
		CHECK(!res.reachedCeiling);
		CHECK(res.measuredKbps >= 9800 && res.measuredKbps <= 10200);
		CHECK(speedTestMessage(res, 18400) == SpeedMessage::NotShown);
	}
	// The settling half second after a step up is not measured, so a burst
	// from the step before doesn't count for the new step
	{
		std::vector<SpeedSample> samples = ramp(0, 300000).samples;
		const std::vector<SpeedStep> before = speedTestSteps(samples);
		for (size_t i = 1; i < samples.size(); ++i)
			if (samples[i].targetKbps != samples[i - 1].targetKbps)
				for (size_t j = i; j < samples.size(); ++j)
					samples[j].bytes += 5000000; // a 40 Mbit burst in the first half second
		const std::vector<SpeedStep> after = speedTestSteps(samples);
		CHECK_EQ(before.size(), after.size());
		for (size_t i = 0; i < before.size(); ++i)
			CHECK_EQ(before[i].carriedKbps, after[i].carriedKbps);
	}
	// A ramp cut short in its first step (connection lost): no result
	{
		std::vector<SpeedSample> samples = ramp(0, 300000).samples;
		samples.resize(12); // 6 seconds
		CHECK(evaluateSpeedTest(samples).verdict == SpeedVerdict::Failed);
	}
	// Cut short later: the steps done still count (a lower bound)
	{
		std::vector<SpeedSample> samples = ramp(0, 300000).samples;
		size_t keep = 0;
		while (keep < samples.size() && samples[keep].ms <= speedTestStepEndMs(2))
			++keep;
		samples.resize(keep);
		const SpeedResult res = evaluateSpeedTest(samples);
		CHECK(res.verdict == SpeedVerdict::AtLeast && !res.reachedCeiling);
		CHECK(res.measuredKbps >= 13000 && res.measuredKbps <= 14000);
	}

	// What the result says. A clean run (AtLeast) is a lower bound: it fits
	// when it carried what the platforms need, and it never says "too slow".
	auto result = [](SpeedVerdict v, int kbps) {
		SpeedResult r;
		r.verdict = v;
		r.measuredKbps = kbps;
		r.suggestedUploadKbps = (kbps / 100) * 100;
		return r;
	};
	// The beta report: 2 platforms need 5.8, the clean test carried about 7.
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 6960), 5800) == SpeedMessage::Handled);
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 7000), 5800) == SpeedMessage::Handled);
	// Exactly what they need, and within the 5 % tolerance below it
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 5800), 5800) == SpeedMessage::Handled);
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 5524), 5800) == SpeedMessage::Handled);
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 5500), 5800) == SpeedMessage::NotShown);
	// The test sent less than needed: no verdict either way, never "too slow"
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 3000), 5800) == SpeedMessage::NotShown);
	for (int kbps : {500, 3000, 5800, 7000, 20000})
		for (int needed : {0, 2000, 5800, 9000, 30000}) {
			const SpeedMessage m = speedTestMessage(result(SpeedVerdict::AtLeast, kbps), needed);
			CHECK(m == SpeedMessage::Handled || m == SpeedMessage::NotShown);
		}
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 7000), 0) == SpeedMessage::Handled);
	// A capped run (20 Mbit/s) still fits what it carried
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 20000), 19000) == SpeedMessage::Handled);

	// Limited (drops or congestion): the figure is the line's limit
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 5000), 5800) == SpeedMessage::TooSlow);
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 5800), 5800) == SpeedMessage::TooSlow);
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 7000), 5800) == SpeedMessage::Tight); // 83 %
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 10000), 5800) == SpeedMessage::Fits);
	// Boundaries: up to 75 % fits, up to 90 % is tight, above is too slow
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 8000), 6000) == SpeedMessage::Fits);
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 7999), 6000) == SpeedMessage::Tight);
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 10000), 9000) == SpeedMessage::Tight);
	CHECK(speedTestMessage(result(SpeedVerdict::Limited, 9999), 9000) == SpeedMessage::TooSlow);

	// No result
	CHECK(speedTestMessage(result(SpeedVerdict::Failed, 7000), 5800) == SpeedMessage::None);
	CHECK(speedTestMessage(result(SpeedVerdict::AtLeast, 0), 5800) == SpeedMessage::None);
	CHECK(speedTestMessage(SpeedResult(), 5800) == SpeedMessage::None);

	// End to end: a clean run at the target for 5.8 Mbit/s fits; a congested
	// run that only got 5 Mbit/s through is too slow.
	CHECK(speedTestMessage(evaluateSpeedTest(run(speedTestLadder(5800).front(), 15)), 5800) ==
	      SpeedMessage::Handled);
	CHECK(speedTestMessage(evaluateSpeedTest(run(5000, 15, 0, 0.6)), 5800) == SpeedMessage::TooSlow);
	CHECK(speedTestMessage(evaluateSpeedTest(run(5000, 15, 2)), 5800) == SpeedMessage::TooSlow);

	TEST_MAIN_END();
}
