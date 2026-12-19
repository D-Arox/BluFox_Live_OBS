// SPDX-License-Identifier: GPL-2.0-or-later
// Decisions for updates: which GitHub release to offer, where the Windows
// setup may be downloaded from, how its SHA-256 is checked, and when an
// update may run at all. Pure C++17, unit tested; the network and the
// installer launch live in src/net/updater.cpp.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace blufox {

// The fixed-name Windows setup every release carries (see release.yml).
constexpr const char *kWindowsSetupAsset = "BluFox-Live-OBS-windows-x64-setup.exe";
// The machine-readable checksums every release carries (sha256sum format).
constexpr const char *kChecksumsAsset = "SHA256SUMS.txt";
// The setup is a few MB; anything far larger is not ours.
constexpr long long kMaxSetupBytes = 64LL * 1024 * 1024;
constexpr long long kMaxChecksumsBytes = 64LL * 1024;

struct ReleaseInfo {
	std::string tag;
	bool prerelease = false;
	bool draft = false;
	std::vector<std::string> assets; // asset names
	std::string notes;               // the release body
};

// Beta updates (pre-releases) are off by default, unless the running
// version is itself a pre-release.
bool defaultBetaUpdates(std::string_view currentVersion);

// True when 'latestTag' is a newer version than 'current'. Pre-releases are
// only offered when 'betaUpdates' is on.
bool isUpdateAvailable(std::string_view current, std::string_view latestTag, bool betaUpdates);

// The newest release that is newer than 'current' and allowed by the beta
// setting; drafts and tags that don't parse are skipped. Index into
// 'releases', or nothing.
std::optional<size_t> pickUpdate(std::string_view current, const std::vector<ReleaseInfo> &releases, bool betaUpdates);

// True when the release has an asset with exactly this name.
bool hasAsset(const ReleaseInfo &release, std::string_view name);

// https://github.com/D-Arox/BluFox_Live_OBS/releases/download/<tag>/<asset>,
// or "" when the tag or the asset name is not safe to put in a URL.
std::string releaseAssetUrl(std::string_view tag, std::string_view asset);

// The first request of a download must be a release asset URL of this
// repository exactly as releaseAssetUrl builds it.
bool isReleaseDownloadUrl(std::string_view url);
// The only redirect a download may follow: GitHub's file storage
// (https://objects.githubusercontent.com/... or https://release-assets.githubusercontent.com/...), port 443.
bool isReleaseRedirectUrl(std::string_view url);

// ---------------------------------------------------------------------------
// Checksums

bool isSha256Hex(std::string_view text);

// The SHA-256 for 'assetName' in a checksums text, lowercase. Reads both
// sha256sum lines ("<hex>  <name>" or "<hex> *<name>") and the release
// notes' lines ("<name>: <hex>"). Empty when the name is missing, is listed
// twice with different values, or the value is malformed.
std::string findChecksum(std::string_view text, std::string_view assetName);

enum class ChecksumVerdict {
	Match,    // the file is the published one
	Mismatch, // the file differs from what was published: never run it
	Missing,  // nothing published for this file: never run it
	Conflict, // the checksums asset and the release notes disagree: never run it
};

// 'fromAsset' and 'fromNotes' come from findChecksum (empty when absent).
// At least one must be present; when both are, they must agree.
ChecksumVerdict verifyChecksum(std::string_view actualHex, std::string_view fromAsset, std::string_view fromNotes);

// ---------------------------------------------------------------------------
// Never while live

struct LiveActivity {
	bool streaming = false;    // OBS's own stream
	bool extraOutputs = false; // any BluFox Live platform output
	bool recording = false;
};

enum class UpdateBlock {
	None,      // an update may download and install
	Streaming, // a stream runs: closing OBS would end it
	Recording, // a recording runs: closing OBS would end it
};

UpdateBlock updateBlock(const LiveActivity &activity);

} // namespace blufox
