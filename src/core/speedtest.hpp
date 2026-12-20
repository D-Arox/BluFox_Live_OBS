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

// The test ramps up: it starts at what the platforms need together (at least
// kSpeedTestMinKbps), holds the first step through the warm-up plus
// kSpeedTestFirstStepSeconds, then goes up by half every
// kSpeedTestStepSeconds while the line keeps up, to kSpeedTestCeilingKbps.
// That is 7 steps and 26 seconds at most.
constexpr int kSpeedTestWarmupSeconds = 3;
constexpr int kSpeedTestFirstStepSeconds = 5;
constexpr int kSpeedTestStepSeconds = 3;
constexpr int kSpeedTestMinKbps = 6000;
constexpr int kSpeedTestCeilingKbps = 50000;
// The first half second after a step up is not measured: the encoder and
// the send buffer move to the new rate then.
constexpr int kSpeedTestSettleMs = 500;

// True only for Twitch's own ingest servers (rtmp:// or rtmps://, hosts under
// twitch.tv or Twitch's contribute.live-video.net). Any other server would put
// the test on a real, public stream, so the test never runs against one.
bool isTwitchIngest(std::string_view serverUrl);

// The key in bandwidth test mode, or empty when there is no usable key.
std::string bandwidthTestKey(std::string_view key);

// The rates the test steps through, from what the platforms need together
// (rounded up to 500 kbit/s, at least kSpeedTestMinKbps) up by half each
// step, the last one exactly kSpeedTestCeilingKbps. The test can only show
// what it sends: a clean step at 9 Mbit/s says the upload is at least 9
// Mbit/s, never that it is only 9. That is why it goes on up.
std::vector<int> speedTestLadder(int plannedTotalKbps);

// When step 'index' of a ladder ends, in ms since the test started.
long long speedTestStepEndMs(size_t index);
// How long the whole ladder takes when every step runs (the longest test).
long long speedTestDurationMs(size_t steps);

// Why the test can't run right now (None: it can).
enum class SpeedTestBlock {
	None,
	NoTwitch,      // neither OBS's stream nor a platform here is Twitch
	NotTwitchHost, // the Twitch server isn't one of Twitch's ingest servers
	Live,          // something is streaming: the same key would end that stream
};

struct SpeedTestPlan {
	// Signed in to BluFox: the test uploads to BluFox's own server, which
	// works for everyone (no Twitch key needed).
	bool blufoxSignedIn = false;
	bool mainIsTwitch = false;
	std::string mainServer; // OBS's own stream server
	bool destinationIsTwitch = false;
	std::string destinationServer; // a Twitch platform added in this plugin
	bool anythingLive = false;
};

enum class SpeedTestSource {
	None,
	BluFox,      // random test data to BluFox's server (the default when signed in)
	MainStream,  // Twitch's bandwidth test with OBS's own Twitch key
	Destination, // Twitch's bandwidth test with a Twitch platform added here
};

// Picks what to test against: BluFox's server when signed in; otherwise
// (or as the fallback when BluFox can't be reached) Twitch's bandwidth test
// with OBS's own stream when it is Twitch, else a Twitch platform added here.
// Never while anything is live. 'block' says why nothing can be used.
SpeedTestSource pickSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block);
// The Twitch test only: what to fall back to when BluFox's server can't be
// reached. Never both at once: the fallback starts only when the BluFox test
// never got going.
SpeedTestSource pickTwitchSpeedTestSource(const SpeedTestPlan &plan, SpeedTestBlock &block);

// One reading of the test stream, taken every half second.
struct SpeedSample {
	long long ms = 0;             // since the test started
	unsigned long long bytes = 0; // sent so far
	int droppedFrames = 0;        // so far
	int totalFrames = 0;          // so far
	double congestion = 0.0;      // 0..1, OBS's estimate right now
	// The rate the test was sending at since the reading before (0: one
	// rate all the way). Readings with the same rate in a row are one step.
	int targetKbps = 0;
};

// What one step of the ramp showed.
struct SpeedStep {
	int targetKbps = 0;
	int carriedKbps = 0;    // what got through in the measured part of the step
	long long windowMs = 0; // how long the measured part was (0: not measured)
	bool drops = false;     // more than 1 % of the frames were dropped
	bool congested = false; // OBS's congestion was above 25 % on average
	bool clean() const { return windowMs > 0 && !drops && !congested; }
};

// The readings split into steps, in order. The warm-up (and the settling
// half second after each step up) is not part of any step's measurement.
std::vector<SpeedStep> speedTestSteps(const std::vector<SpeedSample> &samples);

// After a step: go up to the next rate? Only when the step was clean and
// the encoder really sent (almost) its rate: when the line was fine but the
// encoder could not make more, a higher rate would show nothing new.
bool speedTestShouldStepUp(const SpeedStep &step);

enum class SpeedVerdict {
	Failed,  // not enough readings (the connection did not hold)
	AtLeast, // every step got through cleanly: the upload is at least this fast
	Limited, // frames were held back or the line was congested: this is about the upload
};

struct SpeedResult {
	SpeedVerdict verdict = SpeedVerdict::Failed;
	// AtLeast: the most a clean step carried. Limited: what the line carried
	// at its limit (the clean step before it, if that carried more).
	int measuredKbps = 0;
	// What to put in "Your upload speed": the measurement, rounded down to
	// 100 kbit/s, so the check stays on the safe side.
	int suggestedUploadKbps = 0;
	// AtLeast only: the top step (kSpeedTestCeilingKbps) got through cleanly,
	// so the line is at least that fast and the test stopped there.
	bool reachedCeiling = false;
	int stepsRun = 0; // measured steps
};

// Needs at least 5 seconds of measured readings. Steps after the first one
// that was not clean are ignored.
SpeedResult evaluateSpeedTest(const std::vector<SpeedSample> &samples);
SpeedResult evaluateSpeedSteps(const std::vector<SpeedStep> &steps);

// ---------------------------------------------------------------------------
// The BluFox server test

// What BluFox's server saw of one step: every chunk of it, from the first
// byte of the first one to the last byte of the last one.
struct ServerStep {
	int step = 0; // index into the ladder
	int kbps = 0; // 0: too short to time
};

// The server's timings are the truth about what arrived: a step's carried
// rate is never more than the server measured (data that sat in the PC's
// send buffers doesn't count). A step the server got far less of than the
// plugin handed over (below 80 % of its rate and below 85 % of what the
// plugin counted) was congested: the line didn't carry it.
void applyServerTimings(std::vector<SpeedStep> &steps, const std::vector<ServerStep> &server);

// The size of one upload request at 'kbps': half a second of data, at least
// 64 KiB, at most 'serverMaxBytes' (what the server allows, <= 0: 4 MiB).
long long speedTestChunkBytes(int kbps, long long serverMaxBytes);

// Paces the upload like a stream: 'kbps' worth of data becomes ready to send
// every moment, 30 "frames" a second. Data the line hasn't taken for longer
// than 0.7 s (OBS's own drop threshold) is dropped like OBS drops frames, and
// the backlog is the congestion. So the BluFox test's readings mean the same
// as the Twitch test's and go through the same evaluation.
class SpeedPacer {
public:
	static constexpr double kFps = 30.0;
	static constexpr double kDropAfterSeconds = 0.7;

	void setRate(int kbps);
	// Time passes: more data becomes ready; what waited too long is dropped.
	void advance(long long nowMs);
	// The connection takes up to 'want' bytes; returns how many it may send.
	long long take(long long want);

	int rateKbps() const { return kbps_; }
	unsigned long long sentBytes() const { return sent_; }
	int droppedFrames() const { return static_cast<int>(dropped_); }
	int totalFrames() const { return static_cast<int>(frames_); }
	// 0..1: how full the backlog is (1: data is being dropped).
	double congestion() const;

private:
	int kbps_ = 0;
	long long lastMs_ = -1;
	double ready_ = 0.0; // bytes ready and not sent yet
	double dropped_ = 0.0;
	double frames_ = 0.0;
	unsigned long long sent_ = 0;
};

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
