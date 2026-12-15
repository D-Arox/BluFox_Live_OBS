// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "speedtest.hpp"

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

	// Test bitrate: half again the plan, so a clean run shows real room,
	// within bounds (never above 20 Mbit/s on Twitch's test ingest)
	CHECK_EQ(speedTestTargetKbps(0), kSpeedTestMinKbps);
	CHECK_EQ(speedTestTargetKbps(-5), kSpeedTestMinKbps);
	CHECK_EQ(speedTestTargetKbps(3000), kSpeedTestMinKbps); // 4500 is below the minimum
	CHECK_EQ(speedTestTargetKbps(4000), 6000);
	CHECK_EQ(speedTestTargetKbps(5800), 8700); // the 2-platform case from the beta report
	CHECK_EQ(speedTestTargetKbps(10000), 15000);
	CHECK_EQ(speedTestTargetKbps(13333), 19999);
	CHECK_EQ(speedTestTargetKbps(13334), kSpeedTestMaxKbps);
	CHECK_EQ(speedTestTargetKbps(50000), kSpeedTestMaxKbps);
	CHECK_EQ(kSpeedTestMaxKbps, 20000);
	CHECK_EQ(kSpeedTestSeconds, 15);
	CHECK(speedTestTargetKbps(5800) > 5800);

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
	CHECK(speedTestMessage(evaluateSpeedTest(run(speedTestTargetKbps(5800), 15)), 5800) == SpeedMessage::Handled);
	CHECK(speedTestMessage(evaluateSpeedTest(run(5000, 15, 0, 0.6)), 5800) == SpeedMessage::TooSlow);
	CHECK(speedTestMessage(evaluateSpeedTest(run(5000, 15, 2)), 5800) == SpeedMessage::TooSlow);

	TEST_MAIN_END();
}
