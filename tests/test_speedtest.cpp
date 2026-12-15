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

	// Test bitrate: 20 % above the plan, within bounds
	CHECK_EQ(speedTestTargetKbps(0), kSpeedTestMinKbps);
	CHECK_EQ(speedTestTargetKbps(10000), 12000);
	CHECK_EQ(speedTestTargetKbps(50000), kSpeedTestMaxKbps);
	CHECK_EQ(speedTestTargetKbps(-5), kSpeedTestMinKbps);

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

	TEST_MAIN_END();
}
