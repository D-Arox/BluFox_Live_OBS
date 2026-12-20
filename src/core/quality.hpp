// SPDX-License-Identifier: GPL-2.0-or-later
// Pure decisions about encoders, upload bandwidth and the Twitch rules.
#pragma once

#include "platforms.hpp"

#include <optional>
#include <string>
#include <vector>

namespace blufox {

struct VideoSettings {
	std::string codec = "h264"; // "h264", "hevc" or "av1"
	int bitrateKbps = 0;
	int width = 0;
	int height = 0;
	int fps = 0;
};

// ---------------------------------------------------------------------------
// Encoder sharing

enum class EncoderMode { Auto, Share, Own };

enum class EncoderChoice { ShareMain, OwnEncoder };

enum class EncoderReason {
	SettingsMatch,          // Auto and the settings are the same as the main stream
	UserChoseShare,         // Share was chosen and the platform accepts it
	UserChoseOwn,           // Own was chosen
	MainNotAvailable,       // the main stream is not running, nothing to share
	CodecNotAccepted,       // the platform does not take the main stream's codec
	MainAbovePlatformLimit, // main bitrate/resolution/fps is above the platform's limit
	SettingsDiffer,         // Auto, and the destination asks for other settings
	OtherCanvas,            // the destination streams another canvas (e.g. vertical)
};

struct EncoderDecision {
	EncoderChoice choice = EncoderChoice::OwnEncoder;
	EncoderReason reason = EncoderReason::UserChoseOwn;
	VideoSettings effective; // what this destination will actually send
};

struct MainEncoderInfo {
	bool available = false;
	VideoSettings video;
};

// 'wanted' is what the destination asks for when it uses its own encoder.
// An own encoder is clamped to the platform's limits.
// 'onMainCanvas' is false when the destination streams another canvas, such
// as a vertical one from another plugin; that never shares the main encoder.
EncoderDecision decideEncoder(Platform platform, EncoderMode mode, const VideoSettings &wanted,
			      const MainEncoderInfo &main, bool onMainCanvas = true);

// The same check without a running main stream: would this destination share
// if the main stream had these settings? Used to suggest sharing in the wizard.
bool settingsCanShare(Platform platform, const VideoSettings &wanted, const VideoSettings &main);

// ---------------------------------------------------------------------------
// Twitch rules

struct NamedQuality {
	std::string name;
	Platform platform = Platform::Custom;
	VideoSettings video;
};

// True when 'a' is a visibly better picture than 'b': more lines, then more
// frames, then more bitrate.
bool isHigherQuality(const VideoSettings &a, const VideoSettings &b);

// Names of all destinations that would look better than Twitch. Empty when
// there is no Twitch destination or Twitch is (one of) the best.
std::vector<std::string> twitchFirstViolations(const std::vector<NamedQuality> &outputs);

// Index of the best Twitch output (the one the rules compare against), or -1.
int bestTwitchIndex(const std::vector<NamedQuality> &outputs);

// What "Match Twitch" sets on a destination that looks better than Twitch.
struct TwitchMatch {
	EncoderMode mode = EncoderMode::Auto;
	int height = 0;
	int bitrateKbps = 0;
	VideoSettings effective; // what the destination sends afterwards
};

// Gives the destination Twitch's resolution and bitrate. Auto is kept when
// that makes it no better than Twitch; when Auto would still share a better
// main encoder (or the platform's limits change the result), it gets its own
// encoder so the settings really take effect. 'baseWidth'/'baseHeight' is the
// OBS output (or the destination's canvas) the destination scales from.
TwitchMatch matchDestinationToTwitch(Platform platform, const std::string &ownCodec, const VideoSettings &twitch,
				     const MainEncoderInfo &main, int baseWidth, int baseHeight);

// ---------------------------------------------------------------------------
// OBS's own stream

// What a destination is missing when OBS's own stream is not set up (OBS's
// Settings -> Stream has no usable server or key). OBS refuses to start its
// stream then and shows its own "Missing Stream Setup" dialog.
enum class MainStreamNeed {
	None,
	SharesEncoder, // "Always share the main encoder": there is no main encoder to share
	StartsWithObs, // starts with OBS's Start Streaming button, which can't start
};

MainStreamNeed mainStreamNeed(EncoderMode mode, bool startWithObs, bool onMainCanvas, bool mainStreamConfigured,
			      bool mainActive);

// Combined chat is a BluFox overlay. If one is in the program scene it is in
// every output, including Twitch. 'overlayPathPrefixes' comes from the BluFox
// API (paths of overlays that render combined chat).
bool isCombinedChatOverlay(const std::string &url, const std::vector<std::string> &overlayPathPrefixes);

// ---------------------------------------------------------------------------
// Upload estimate

struct OutputLoad {
	std::string name;
	Platform platform = Platform::Custom;
	int videoKbps = 0;
	int audioKbps = 0;
	bool isMain = false; // the OBS main stream (never suggested for lowering)
	int height = 0;
	bool running = false; // live or reconnecting right now
};

enum class UploadVerdict { Unknown, Ok, Tight, TooLow };

struct UploadAssessment {
	int totalKbps = 0;
	UploadVerdict verdict = UploadVerdict::Unknown;
	// Index into the input of the destination we suggest lowering, or -1.
	int suggestLowerIndex = -1;
	int suggestHeight = 0;      // e.g. 720
	int suggestBitrateKbps = 0; // e.g. 3000
};

int totalUploadKbps(const std::vector<OutputLoad> &outputs);

// The figure the dock shows: while anything runs, the upload of the running
// outputs ("in use"); otherwise what all of them would need ("if all go live").
struct UploadFigure {
	bool live = false;
	int kbps = 0;
};
UploadFigure uploadFigure(const std::vector<OutputLoad> &outputs);

// How the upload figure is known.
enum class UploadBound {
	// The line's limit, or a figure the user gave: up to 75 % of it is Ok, up
	// to 90 % is Tight, above is TooLow.
	Measured,
	// The upload test carried this much without drops or congestion. The line
	// may well be faster, so it is only a lower bound: up to this figure (plus
	// kUploadAtLeastTolerancePercent) is Ok, above it nothing is known
	// (Unknown). It never says Tight or TooLow.
	AtLeast,
};

constexpr int kUploadAtLeastTolerancePercent = 5;

// The verdict for 'totalKbps' on an upload of 'uploadKbps' (<= 0: unknown).
UploadVerdict uploadVerdict(int totalKbps, int uploadKbps, UploadBound bound = UploadBound::Measured);

// uploadKbps <= 0 means unknown. See uploadVerdict for the thresholds. Every
// platform is a full upload of its own, even when the encoder is shared.
UploadAssessment assessUpload(const std::vector<OutputLoad> &outputs, int uploadKbps,
			      UploadBound bound = UploadBound::Measured);

// ---------------------------------------------------------------------------
// What Go live sends

// The bitrate of OBS's stream encoder in Advanced output mode: the value
// saved in the profile (streamEncoder.json) or, when none is saved there,
// the encoder's own default (OBS saves only values that were changed; x264's
// default is 6000 kbps, NVENC's 10000 kbps). <= 0 means "not there"; with
// neither, OBS's Simple mode default of 2500 kbps.
int streamEncoderBitrateKbps(int savedKbps, int encoderDefaultKbps);

// "1920x1080" -> 1920 and 1080 (OBS's "RescaleRes"). False for anything else.
bool parseResolution(const std::string &text, int &width, int &height);

// OBS's own stream, as Go live would start it.
struct GoLiveMain {
	bool configured = false; // Settings -> Stream has a server and key
	bool withGoLive = true;  // Go live starts OBS's stream too (the dock's switch)
	Platform platform = Platform::Custom;
	VideoSettings video; // what OBS's stream encoder sends
	int audioKbps = 160;
	int audioTrack = 1;
};

// One platform added in the plugin.
struct GoLiveDestination {
	std::string id;
	std::string name;
	Platform platform = Platform::Custom;
	bool enabled = true;
	bool startWithObs = true; // switched on for Go live
	bool hasKey = true;       // without a key it can't start
	EncoderMode mode = EncoderMode::Auto;
	VideoSettings wanted; // its own settings (OutputManager::wantedSettings)
	bool onMainCanvas = true;
	int audioKbps = 160;
	int audioTrack = 1;
};

struct GoLiveStream {
	std::string id; // empty: OBS's own stream
	std::string name;
	Platform platform = Platform::Custom;
	bool isMain = false;
	bool sharesMainEncoder = false;
	VideoSettings video; // what it really sends
	int audioKbps = 0;
	int totalKbps() const;
};

// Every stream Go live starts, with what each one sends: OBS's own stream
// (when it joins and can start) and every switched-on platform with a key.
// A platform that shares OBS's encoder sends OBS's bitrate (and OBS's audio
// when it uses the same track), but it is still a full upload of its own:
// every platform gets its own copy over the line. Nothing is counted twice.
std::vector<GoLiveStream> goLiveStreams(const GoLiveMain &main, const std::vector<GoLiveDestination> &destinations);

// What they need together.
int goLiveTotalKbps(const std::vector<GoLiveStream> &streams);

// True when OBS's own stream to Twitch is above what Twitch's broadcasting
// guidelines list for a stream from OBS (1080p60). Not when OBS uses Twitch's
// Enhanced Broadcasting, where Twitch sets the qualities itself.
bool twitchMainAboveGuidelines(const VideoSettings &main, bool enhancedBroadcasting);

// "Not now" on that note: hidden for the height and frame rate it was
// dismissed at, until OBS's video settings change. Kept in memory only, so
// the note comes back when OBS restarts. A setting not read yet (height 0)
// changes nothing.
class QualityNoteDismissal {
public:
	void dismiss(const VideoSettings &v);
	// Call on every check with OBS's current setting: true while the note
	// stays hidden. A different setting ends the dismissal for good.
	bool hides(const VideoSettings &current);
	bool active() const { return height_ > 0; }

private:
	int height_ = 0;
	int fps_ = 0;
};

// ---------------------------------------------------------------------------
// Extra encoder load, shown before going live

struct EncoderLoadInput {
	std::string name;
	bool sharesMain = false;
	bool hardware = false; // GPU encoder (NVENC, AMF, QSV, Apple VT, VA-API)
	VideoSettings video;
};

struct EncoderLoad {
	std::string name;
	bool hardware = false;
	int percentOfMain = 0; // pixel rate compared with the main encoder
};

// One entry per destination that needs its own encoder. Shared encoders cost
// nothing extra and are left out.
std::vector<EncoderLoad> estimateExtraEncoderLoad(const VideoSettings &main,
						  const std::vector<EncoderLoadInput> &outputs);

// True for encoder ids that run on the GPU or a media engine.
bool isHardwareEncoderId(const std::string &encoderId);

// Suggested bitrate for a resolution at a frame rate (H.264, the platforms'
// own recommendations, rounded).
int recommendedBitrateKbps(int height, int fps);

// The same for one platform, from its published recommendations:
// - Twitch: its broadcasting guidelines, never above 6000 kbps (the maximum
//   OBS's services.json and Twitch recommend).
// - YouTube: the minimum H.264 setting of YouTube's live bitrate table, so the
//   picture is clean without asking for an unrealistic upload.
// - Kick and Custom: the general table above, within the platform's limit.
int recommendedBitrateKbps(Platform platform, int height, int fps);

// The bitrate a new destination starts with. The main stream's bitrate when it
// is at least the recommendation and within the platform's limit (6000 kbps
// for Twitch; then the destination can share the main encoder); otherwise
// the recommendation.
int defaultBitrateKbps(Platform platform, int height, int fps, int mainBitrateKbps);

} // namespace blufox
