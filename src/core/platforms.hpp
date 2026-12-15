// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace blufox {

enum class Platform { Twitch, YouTube, Kick, Custom };

struct PlatformInfo {
	Platform platform;
	const char *id;            // stable id used in config files and API reports
	const char *displayName;   // brand name, not translated
	const char *defaultServer; // prefilled server, may be empty
	const char *keyHelpUrl;    // the platform's own help page, empty for Custom
	int maxBitrateKbps;        // what the platform accepts for video
	int maxHeight;
	int maxFps;
	bool requiresSecure;             // only rtmps:// is accepted
	std::vector<std::string> codecs; // video codecs the platform accepts over RTMP
};

const PlatformInfo &platformInfo(Platform p);
const std::vector<Platform> &allPlatforms();
// Unknown ids map to Custom.
Platform platformFromId(std::string_view id);

// Best guess of the platform behind OBS's own stream settings, from the
// service name ("Twitch", "YouTube - RTMPS", ...) and the server URL.
Platform detectPlatform(std::string_view serviceName, std::string_view server);

} // namespace blufox
