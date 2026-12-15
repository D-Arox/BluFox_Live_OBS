// SPDX-License-Identifier: GPL-2.0-or-later
// Per-platform checks of the server and the stream key, run when a platform
// is saved and again right before an output starts.
#pragma once

#include "platforms.hpp"

#include <string_view>

namespace blufox {

enum class KeyCheck {
	Ok,
	Empty,
	HasWhitespace, // spaces or line breaks inside the key: a copy/paste slip
	LooksLikeUrl,  // the server was pasted into the key field
	TooLong,
	UnexpectedShape, // does not look like this platform's keys (warning only)
};

KeyCheck checkStreamKey(Platform platform, std::string_view key);

// True when a check result must stop the output from starting.
inline bool isBlocking(KeyCheck c)
{
	return c != KeyCheck::Ok && c != KeyCheck::UnexpectedShape;
}

enum class ServerHostCheck {
	Ok,
	UnexpectedHost, // e.g. a YouTube server saved under Kick (warning only)
	Invalid,        // could not be parsed at all
};

ServerHostCheck checkServerHost(Platform platform, std::string_view serverUrl);

// True when saving this server should warn that the stream key travels
// unencrypted: an rtmp:// server, unless it is the platform's own default or
// one of Twitch's own ingests (OBS's services.json offers Twitch only over
// rtmp://, so warning there would only scare people off the normal setup).
bool warnInsecureServer(Platform platform, std::string_view serverUrl);

} // namespace blufox
