// SPDX-License-Identifier: GPL-2.0-or-later
// The wizard's upload test: a short, timed test stream to the user's own
// Twitch ingest in Twitch's bandwidth test mode (the stream key with
// "?bandwidthtest=true"; Twitch takes the video but does not show it on the
// channel). No third-party speed test service and nothing to BluFox.
// Pure C++17, unit tested; the OBS side is src/multistream/speed_test.cpp.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace blufox {

constexpr int kSpeedTestSeconds = 15;
constexpr int kSpeedTestWarmupSeconds = 3;
constexpr int kSpeedTestMinKbps = 6000;
constexpr int kSpeedTestMaxKbps = 20000;

// True only for Twitch's own ingest servers (rtmp:// or rtmps://, hosts under
// twitch.tv or Twitch's contribute.live-video.net). Any other server would put
// the test on a real, public stream, so the test never runs against one.
bool isTwitchIngest(std::string_view serverUrl);

// The key in bandwidth test mode, or empty when there is no usable key.
std::string bandwidthTestKey(std::string_view key);

// How fast the test stream sends: half again what the platforms will need
// together, so a clean run shows real room, at least kSpeedTestMinKbps and at
// most kSpeedTestMaxKbps. The test can only show what it sends: a clean run
// at 9 Mbit/s says the upload is at least 9 Mbit/s, never that it is only 9.
int speedTestTargetKbps(int plannedTotalKbps);

// Why the test can't run right now (None: it can).
enum class SpeedTestBlock {
	None,
	NoTwitch,      // neither OBS's stream nor a platform here is Twitch
	NotTwitchHost, // the Twitch server isn't one of Twitch's ingest servers
	Live,          // something is streaming: the same key would end that stream
};

struct SpeedTestPlan {
	bool mainIsTwitch = false;
	std::string mainServer; // OBS's own stream server
	bool destinationIsTwitch = false;
	std::string destinationServer; // a Twitch platform added in this plugin
	bool anythingLive = false;
};

enum class SpeedTestSource { None, MainStream, Destination };

// Picks what to test against: OBS's own stream when it is Twitch, otherwise a
// Twitch platform added here. 'block' says why nothing can be used.
SpeedTestSource pickSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block);

// One reading of the test stream, taken every half second.
struct SpeedSample {
	long long ms = 0;             // since the test started
	unsigned long long bytes = 0; // sent so far
	int droppedFrames = 0;        // so far
	int totalFrames = 0;          // so far
	double congestion = 0.0;      // 0..1, OBS's estimate right now
};

enum class SpeedVerdict {
	Failed,  // not enough readings (the connection did not hold)
	AtLeast, // it carried everything the test sent: the upload is at least this fast
	Limited, // frames were held back or the line was congested: this is about the upload
};

struct SpeedResult {
	SpeedVerdict verdict = SpeedVerdict::Failed;
	int measuredKbps = 0;
	// What to put in "Your upload speed": the measurement, rounded down to
	// 100 kbit/s, so the check stays on the safe side.
	int suggestedUploadKbps = 0;
};

SpeedResult evaluateSpeedTest(const std::vector<SpeedSample> &samples);

// What the result screen says, for platforms that need 'neededKbps' together.
// Only a Limited result (drops or congestion) can say "too slow" or "tight":
// an AtLeast result is a lower bound and never a ceiling.
enum class SpeedMessage {
	None,     // no result: the test failed
	Handled,  // AtLeast and it carried what they need: it fits
	NotShown, // AtLeast, but the test sent less than they need: no verdict, test again
	Fits,     // Limited, but what it carried leaves enough room
	Tight,    // Limited: what it carried is just about what they need
	TooSlow,  // Limited: it carried less than they need
};

SpeedMessage speedTestMessage(const SpeedResult &result, int neededKbps);

} // namespace blufox
