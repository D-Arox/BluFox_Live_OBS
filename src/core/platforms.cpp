// SPDX-License-Identifier: GPL-2.0-or-later
#include "platforms.hpp"

namespace blufox {

namespace {

// Limits are the published ingest limits of each platform as of 2026 and are
// only used for warnings and for the encoder sharing decision.
//
// Default servers follow OBS's own list (plugins/rtmp-services/data/services.json):
// - YouTube: the primary RTMPS ingest, exactly as OBS lists it.
// - Twitch: OBS lists only rtmp:// ingests for Twitch, so the default stays
//   Twitch's own rtmp:// ingest (see warnInsecureServer in presets.hpp).
// - Kick: not in OBS's list; every channel gets its own RTMPS server from the
//   Kick dashboard, so there is no default to prefill.
const std::vector<PlatformInfo> &table()
{
	static const std::vector<PlatformInfo> t{
		{Platform::Twitch,
		 "twitch",
		 "Twitch",
		 "rtmp://live.twitch.tv/app",
		 "https://help.twitch.tv/s/article/twitch-stream-key-faq",
		 8500,
		 1080,
		 60,
		 false,
		 {"h264"}},
		{Platform::YouTube,
		 "youtube",
		 "YouTube",
		 "rtmps://a.rtmps.youtube.com:443/live2",
		 "https://support.google.com/youtube/answer/2907883",
		 51000,
		 2160,
		 60,
		 false,
		 {"h264", "hevc", "av1"}},
		{Platform::Kick,
		 "kick",
		 "Kick",
		 "",
		 "https://help.kick.com/en/articles/7066931-how-to-stream-on-kick-com",
		 8000,
		 1080,
		 60,
		 true,
		 {"h264"}},
		{Platform::Custom, "custom", "Custom", "", "", 1000000, 4320, 240, false, {"h264", "hevc", "av1"}},
	};
	return t;
}

} // namespace

const PlatformInfo &platformInfo(Platform p)
{
	for (const auto &info : table())
		if (info.platform == p)
			return info;
	return table().back();
}

const std::vector<Platform> &allPlatforms()
{
	static const std::vector<Platform> list{Platform::Twitch, Platform::YouTube, Platform::Kick, Platform::Custom};
	return list;
}

Platform platformFromId(std::string_view id)
{
	for (const auto &info : table())
		if (id == info.id)
			return info.platform;
	return Platform::Custom;
}

namespace {

bool containsNoCase(std::string_view hay, std::string_view needle)
{
	if (needle.empty() || hay.size() < needle.size())
		return false;
	for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
		bool match = true;
		for (size_t j = 0; j < needle.size(); ++j) {
			char a = hay[i + j];
			if (a >= 'A' && a <= 'Z')
				a = static_cast<char>(a - 'A' + 'a');
			if (a != needle[j]) {
				match = false;
				break;
			}
		}
		if (match)
			return true;
	}
	return false;
}

} // namespace

Platform detectPlatform(std::string_view serviceName, std::string_view server)
{
	if (containsNoCase(serviceName, "twitch") || containsNoCase(server, "twitch.tv"))
		return Platform::Twitch;
	if (containsNoCase(serviceName, "youtube") || containsNoCase(server, "youtube.com"))
		return Platform::YouTube;
	if (containsNoCase(serviceName, "kick") || containsNoCase(server, "kick.com"))
		return Platform::Kick;
	return Platform::Custom;
}

} // namespace blufox
