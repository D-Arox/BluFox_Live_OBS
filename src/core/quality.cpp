// SPDX-License-Identifier: GPL-2.0-or-later
#include "quality.hpp"
#include "url.hpp"

#include <algorithm>

namespace blufox {

namespace {

bool platformAcceptsCodec(const PlatformInfo &info, const std::string &codec)
{
	return std::find(info.codecs.begin(), info.codecs.end(), codec) != info.codecs.end();
}

bool withinPlatformLimits(const PlatformInfo &info, const VideoSettings &v)
{
	return v.bitrateKbps <= info.maxBitrateKbps && v.height <= info.maxHeight && v.fps <= info.maxFps;
}

VideoSettings clampToPlatform(const PlatformInfo &info, VideoSettings v)
{
	v.bitrateKbps = std::min(v.bitrateKbps, info.maxBitrateKbps);
	if (v.height > info.maxHeight && v.height > 0) {
		v.width = static_cast<int>(static_cast<long long>(v.width) * info.maxHeight / v.height);
		v.width -= v.width % 2;
		v.height = info.maxHeight;
	}
	if (!platformAcceptsCodec(info, v.codec))
		v.codec = "h264";
	return v;
}

bool sameSettings(const VideoSettings &a, const VideoSettings &b)
{
	return a.codec == b.codec && a.bitrateKbps == b.bitrateKbps && a.width == b.width && a.height == b.height;
}

} // namespace

EncoderDecision decideEncoder(Platform platform, EncoderMode mode, const VideoSettings &wanted,
			      const MainEncoderInfo &main, bool onMainCanvas)
{
	const PlatformInfo &info = platformInfo(platform);
	EncoderDecision d;
	d.choice = EncoderChoice::OwnEncoder;
	d.effective = clampToPlatform(info, wanted);
	if (main.available)
		d.effective.fps = main.video.fps; // one canvas: the frame rate is always the main one

	if (!onMainCanvas) {
		d.reason = EncoderReason::OtherCanvas;
		d.effective.fps = wanted.fps;
		return d;
	}
	if (mode == EncoderMode::Own) {
		d.reason = EncoderReason::UserChoseOwn;
		return d;
	}
	if (!main.available) {
		d.reason = EncoderReason::MainNotAvailable;
		return d;
	}
	if (!platformAcceptsCodec(info, main.video.codec)) {
		d.reason = EncoderReason::CodecNotAccepted;
		return d;
	}
	if (!withinPlatformLimits(info, main.video)) {
		d.reason = EncoderReason::MainAbovePlatformLimit;
		return d;
	}
	if (mode == EncoderMode::Share) {
		d.choice = EncoderChoice::ShareMain;
		d.reason = EncoderReason::UserChoseShare;
		d.effective = main.video;
		return d;
	}
	if (sameSettings(wanted, main.video)) {
		d.choice = EncoderChoice::ShareMain;
		d.reason = EncoderReason::SettingsMatch;
		d.effective = main.video;
		return d;
	}
	d.reason = EncoderReason::SettingsDiffer;
	return d;
}

bool settingsCanShare(Platform platform, const VideoSettings &wanted, const VideoSettings &main)
{
	MainEncoderInfo info;
	info.available = true;
	info.video = main;
	return decideEncoder(platform, EncoderMode::Auto, wanted, info).choice == EncoderChoice::ShareMain;
}

bool isHigherQuality(const VideoSettings &a, const VideoSettings &b)
{
	if (a.height != b.height)
		return a.height > b.height;
	if (a.fps != b.fps)
		return a.fps > b.fps;
	return a.bitrateKbps > b.bitrateKbps;
}

std::vector<std::string> twitchFirstViolations(const std::vector<NamedQuality> &outputs)
{
	std::vector<std::string> result;
	const NamedQuality *twitch = nullptr;
	for (const auto &o : outputs) {
		if (o.platform != Platform::Twitch)
			continue;
		// With more than one Twitch output, compare against the best one.
		if (!twitch || isHigherQuality(o.video, twitch->video))
			twitch = &o;
	}
	if (!twitch)
		return result;
	for (const auto &o : outputs) {
		if (o.platform == Platform::Twitch)
			continue;
		if (isHigherQuality(o.video, twitch->video))
			result.push_back(o.name);
	}
	return result;
}

int bestTwitchIndex(const std::vector<NamedQuality> &outputs)
{
	int best = -1;
	for (size_t i = 0; i < outputs.size(); ++i) {
		if (outputs[i].platform != Platform::Twitch)
			continue;
		if (best < 0 || isHigherQuality(outputs[i].video, outputs[static_cast<size_t>(best)].video))
			best = static_cast<int>(i);
	}
	return best;
}

TwitchMatch matchDestinationToTwitch(Platform platform, const std::string &ownCodec, const VideoSettings &twitch,
				     const MainEncoderInfo &main, int baseWidth, int baseHeight)
{
	VideoSettings wanted;
	wanted.codec = ownCodec.empty() ? "h264" : ownCodec;
	wanted.bitrateKbps = twitch.bitrateKbps;
	wanted.height = twitch.height > 0 && twitch.height < baseHeight ? twitch.height : baseHeight;
	wanted.width = baseHeight > 0 ? static_cast<int>(static_cast<long long>(baseWidth) * wanted.height / baseHeight)
				      : baseWidth;
	wanted.width -= wanted.width % 2;
	wanted.fps = main.available ? main.video.fps : twitch.fps;

	TwitchMatch m;
	m.height = wanted.height;
	m.bitrateKbps = wanted.bitrateKbps;
	m.mode = EncoderMode::Auto;
	m.effective = decideEncoder(platform, EncoderMode::Auto, wanted, main).effective;
	if (isHigherQuality(m.effective, twitch)) {
		m.mode = EncoderMode::Own;
		m.effective = decideEncoder(platform, EncoderMode::Own, wanted, main).effective;
	}
	return m;
}

MainStreamNeed mainStreamNeed(EncoderMode mode, bool startWithObs, bool onMainCanvas, bool mainStreamConfigured,
			      bool mainActive)
{
	if (mainStreamConfigured || mainActive)
		return MainStreamNeed::None;
	if (mode == EncoderMode::Share && onMainCanvas)
		return MainStreamNeed::SharesEncoder;
	if (startWithObs)
		return MainStreamNeed::StartsWithObs;
	return MainStreamNeed::None;
}

bool isCombinedChatOverlay(const std::string &url, const std::vector<std::string> &overlayPathPrefixes)
{
	if (overlayPathPrefixes.empty())
		return false;
	const ParsedUrl parsed = parseUrl(url);
	if (!parsed.ok || (parsed.scheme != "https" && parsed.scheme != "http"))
		return false;
	if (!hostMatchesPattern(parsed.host, "*.blufox-studio.com"))
		return false;
	for (const auto &prefix : overlayPathPrefixes) {
		if (prefix.empty() || prefix[0] != '/')
			continue;
		if (parsed.path.compare(0, prefix.size(), prefix) == 0)
			return true;
	}
	return false;
}

int totalUploadKbps(const std::vector<OutputLoad> &outputs)
{
	long long total = 0;
	for (const auto &o : outputs)
		total += std::max(0, o.videoKbps) + std::max(0, o.audioKbps);
	return static_cast<int>(std::min<long long>(total, 1000000000LL));
}

UploadFigure uploadFigure(const std::vector<OutputLoad> &outputs)
{
	UploadFigure f;
	std::vector<OutputLoad> running;
	for (const auto &o : outputs)
		if (o.running)
			running.push_back(o);
	f.live = !running.empty();
	f.kbps = totalUploadKbps(f.live ? running : outputs);
	return f;
}

std::vector<EncoderLoad> estimateExtraEncoderLoad(const VideoSettings &main,
						  const std::vector<EncoderLoadInput> &outputs)
{
	std::vector<EncoderLoad> result;
	const double mainRate =
		static_cast<double>(std::max(1, main.width)) * std::max(1, main.height) * std::max(1, main.fps);
	for (const auto &o : outputs) {
		if (o.sharesMain)
			continue;
		const double rate = static_cast<double>(std::max(1, o.video.width)) * std::max(1, o.video.height) *
				    std::max(1, o.video.fps);
		EncoderLoad l;
		l.name = o.name;
		l.hardware = o.hardware;
		l.percentOfMain = static_cast<int>(rate * 100.0 / mainRate + 0.5);
		result.push_back(l);
	}
	return result;
}

bool isHardwareEncoderId(const std::string &encoderId)
{
	std::string id = encoderId;
	for (auto &c : id)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	const char *software[] = {"obs_x264", "ffmpeg_svt_av1", "ffmpeg_aom_av1", "obs_x265", "ffmpeg_openh264"};
	for (const char *s : software)
		if (id == s)
			return false;
	const char *hardware[] = {"nvenc", "amf", "amd", "qsv", "quicksync", "videotoolbox", "apple", "vaapi", "v4l2"};
	for (const char *h : hardware)
		if (id.find(h) != std::string::npos)
			return true;
	return false;
}

int recommendedBitrateKbps(int height, int fps)
{
	const bool high = fps > 30;
	if (height >= 1440)
		return high ? 12000 : 9000;
	if (height >= 1080)
		return high ? 6000 : 4500;
	if (height >= 900)
		return high ? 4500 : 3500;
	if (height >= 720)
		return high ? 3000 : 2500;
	if (height >= 480)
		return high ? 2000 : 1500;
	return 1000;
}

int recommendedBitrateKbps(Platform platform, int height, int fps)
{
	const bool high = fps > 30;
	int kbps = 0;
	switch (platform) {
	case Platform::Twitch:
		if (height >= 1080)
			kbps = high ? 6000 : 4500;
		else if (height >= 720)
			kbps = high ? 4500 : 3000;
		else if (height >= 480)
			kbps = high ? 2000 : 1500;
		else
			kbps = 1000;
		return std::min(kbps, 6000);
	case Platform::YouTube:
		if (height >= 2160)
			kbps = high ? 14000 : 11000;
		else if (height >= 1440)
			kbps = high ? 8000 : 7000;
		else if (height >= 1080)
			kbps = high ? 6000 : 5000;
		else if (height >= 720)
			kbps = 3000;
		else if (height >= 480)
			kbps = 1500;
		else
			kbps = 1000;
		break;
	case Platform::Kick:
	case Platform::Custom:
		kbps = recommendedBitrateKbps(height, fps);
		break;
	}
	return std::min(kbps, platformInfo(platform).maxBitrateKbps);
}

int defaultBitrateKbps(Platform platform, int height, int fps, int mainBitrateKbps)
{
	const int recommended = recommendedBitrateKbps(platform, height, fps);
	// Twitch accepts more than 6000 kbps, but recommends staying at or below it.
	const int limit = platform == Platform::Twitch ? 6000 : platformInfo(platform).maxBitrateKbps;
	if (mainBitrateKbps >= recommended && mainBitrateKbps <= limit)
		return mainBitrateKbps;
	return recommended;
}

UploadVerdict uploadVerdict(int totalKbps, int uploadKbps, UploadBound bound)
{
	if (uploadKbps <= 0)
		return UploadVerdict::Unknown;
	const long long total = std::max(0, totalKbps);
	const long long upload = uploadKbps;
	if (bound == UploadBound::AtLeast) {
		// Proven: the line carried this much without trouble. Beyond it the
		// test says nothing, so neither "fits" nor "too slow".
		return total * 100 <= upload * (100 + kUploadAtLeastTolerancePercent) ? UploadVerdict::Ok
										      : UploadVerdict::Unknown;
	}
	if (total * 100 <= upload * 75)
		return UploadVerdict::Ok;
	if (total * 100 <= upload * 90)
		return UploadVerdict::Tight;
	return UploadVerdict::TooLow;
}

UploadAssessment assessUpload(const std::vector<OutputLoad> &outputs, int uploadKbps, UploadBound bound)
{
	UploadAssessment a;
	a.totalKbps = totalUploadKbps(outputs);
	a.verdict = uploadVerdict(a.totalKbps, uploadKbps, bound);
	if (a.verdict == UploadVerdict::Ok || a.verdict == UploadVerdict::Unknown)
		return a;

	// Suggest lowering the most expensive extra destination (never Twitch, so
	// Twitch keeps the best quality, and never the OBS main stream) to 720p.
	int best = -1;
	for (size_t i = 0; i < outputs.size(); ++i) {
		const auto &o = outputs[i];
		if (o.isMain || o.platform == Platform::Twitch || o.height <= 720)
			continue;
		if (best < 0 || o.videoKbps > outputs[static_cast<size_t>(best)].videoKbps)
			best = static_cast<int>(i);
	}
	if (best >= 0) {
		a.suggestLowerIndex = best;
		a.suggestHeight = 720;
		a.suggestBitrateKbps = recommendedBitrateKbps(720, 60);
	}
	return a;
}

int streamEncoderBitrateKbps(int savedKbps, int encoderDefaultKbps)
{
	if (savedKbps > 0)
		return savedKbps;
	if (encoderDefaultKbps > 0)
		return encoderDefaultKbps;
	return 2500;
}

bool parseResolution(const std::string &text, int &width, int &height)
{
	const size_t x = text.find('x');
	if (x == std::string::npos || x == 0 || x + 1 >= text.size() || x > 5 || text.size() - x - 1 > 5)
		return false;
	int w = 0;
	int h = 0;
	for (size_t i = 0; i < text.size(); ++i) {
		if (i == x)
			continue;
		if (text[i] < '0' || text[i] > '9')
			return false;
		int &v = i < x ? w : h;
		v = v * 10 + (text[i] - '0');
	}
	if (w <= 0 || h <= 0)
		return false;
	width = w;
	height = h;
	return true;
}

int GoLiveStream::totalKbps() const
{
	return std::max(0, video.bitrateKbps) + std::max(0, audioKbps);
}

std::vector<GoLiveStream> goLiveStreams(const GoLiveMain &main, const std::vector<GoLiveDestination> &destinations)
{
	std::vector<GoLiveStream> out;
	// Go live starts OBS's stream only when it is switched on and set up;
	// without it there is no main encoder to share.
	const bool mainStarts = main.configured && main.withGoLive;
	MainEncoderInfo encoder;
	encoder.available = mainStarts;
	encoder.video = main.video;
	if (mainStarts) {
		GoLiveStream s;
		s.platform = main.platform;
		s.isMain = true;
		s.video = main.video;
		s.audioKbps = main.audioKbps;
		out.push_back(s);
	}
	for (const GoLiveDestination &d : destinations) {
		if (!d.enabled || !d.startWithObs || !d.hasKey)
			continue;
		const EncoderDecision decision = decideEncoder(d.platform, d.mode, d.wanted, encoder, d.onMainCanvas);
		GoLiveStream s;
		s.id = d.id;
		s.name = d.name;
		s.platform = d.platform;
		s.sharesMainEncoder = decision.choice == EncoderChoice::ShareMain;
		s.video = decision.effective;
		// OBS's audio encoder is shared when the platform uses its track.
		s.audioKbps = mainStarts && d.audioTrack == main.audioTrack ? main.audioKbps : d.audioKbps;
		out.push_back(s);
	}
	return out;
}

int goLiveTotalKbps(const std::vector<GoLiveStream> &streams)
{
	long long total = 0;
	for (const GoLiveStream &s : streams)
		total += s.totalKbps();
	return static_cast<int>(std::min<long long>(total, 1000000000LL));
}

bool twitchMainAboveGuidelines(const VideoSettings &main, bool enhancedBroadcasting)
{
	if (enhancedBroadcasting)
		return false;
	const PlatformInfo &twitch = platformInfo(Platform::Twitch);
	return main.height > twitch.maxHeight || main.fps > twitch.maxFps;
}

void QualityNoteDismissal::dismiss(const VideoSettings &v)
{
	height_ = v.height > 0 ? v.height : 0;
	fps_ = v.height > 0 ? v.fps : 0;
}

bool QualityNoteDismissal::hides(const VideoSettings &current)
{
	if (height_ <= 0)
		return false;
	if (current.height <= 0)
		return true;
	if (current.height == height_ && current.fps == fps_)
		return true;
	height_ = 0;
	fps_ = 0;
	return false;
}

} // namespace blufox
