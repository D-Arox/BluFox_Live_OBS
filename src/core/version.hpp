// SPDX-License-Identifier: GPL-2.0-or-later
// Version parsing for the update check. The update check only compares the
// latest release tag with the running version; it never downloads anything.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace blufox {

struct Version {
	int major = 0;
	int minor = 0;
	int patch = 0;
	std::string prerelease; // empty for a normal release
};

// Accepts "1.2.3", "v1.2.3" and "1.2.3-beta.1". Rejects anything else,
// including build metadata, leading zeros and more than 9 digits per part.
std::optional<Version> parseVersion(std::string_view text);

// <0 when a < b, 0 when equal, >0 when a > b (SemVer 2.0 precedence).
int compareVersions(const Version &a, const Version &b);

// True only when 'latestTag' parses and is a newer version than 'current'.
// A pre-release tag is never offered to someone on a normal release.
bool isUpdateAvailable(std::string_view current, std::string_view latestTag);

// True when the tag is safe to put into a GitHub release URL.
bool isSafeReleaseTag(std::string_view tag);

// https://github.com/D-Arox/BluFox_Live_OBS/releases/tag/<tag>, or "" when
// the tag is not safe. The link is built here and never taken from the API.
std::string releasePageUrl(std::string_view tag);

} // namespace blufox
