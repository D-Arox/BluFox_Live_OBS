// SPDX-License-Identifier: GPL-2.0-or-later
#include "update.hpp"
#include "url.hpp"
#include "version.hpp"

#include <cctype>

namespace blufox {

namespace {

constexpr std::string_view kRepoDownloadPrefix = "https://github.com/D-Arox/BluFox_Live_OBS/releases/download/";

bool isAssetNameChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
	       c == '_';
}

bool isSafeAssetName(std::string_view name)
{
	if (name.empty() || name.size() > 128 || name.front() == '.')
		return false;
	for (const char c : name)
		if (!isAssetNameChar(c))
			return false;
	return name.find("..") == std::string_view::npos;
}

std::string_view trim(std::string_view s)
{
	while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
		s.remove_prefix(1);
	while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
		s.remove_suffix(1);
	return s;
}

std::string lowerHex(std::string_view hex)
{
	std::string out(hex);
	for (char &c : out)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return out;
}

// One line of a checksums text: the name and the hash, or nothing.
bool parseChecksumLine(std::string_view line, std::string_view &name, std::string_view &hex)
{
	line = trim(line);
	if (line.empty())
		return false;
	// sha256sum: "<64 hex>  <name>" or "<64 hex> *<name>"
	if (line.size() > 66 && isSha256Hex(line.substr(0, 64)) && line[64] == ' ') {
		std::string_view rest = line.substr(65);
		if (!rest.empty() && (rest.front() == ' ' || rest.front() == '*'))
			rest.remove_prefix(1);
		hex = line.substr(0, 64);
		name = trim(rest);
		return !name.empty();
	}
	// Release notes: "<name>: <64 hex>"
	const size_t colon = line.rfind(':');
	if (colon == std::string_view::npos)
		return false;
	const std::string_view value = trim(line.substr(colon + 1));
	if (!isSha256Hex(value))
		return false;
	hex = value;
	name = trim(line.substr(0, colon));
	return !name.empty();
}

} // namespace

bool defaultBetaUpdates(std::string_view currentVersion)
{
	const auto v = parseVersion(currentVersion);
	return v && !v->prerelease.empty();
}

bool isUpdateAvailable(std::string_view current, std::string_view latestTag, bool betaUpdates)
{
	const auto cur = parseVersion(current);
	const auto latest = parseVersion(latestTag);
	if (!cur || !latest)
		return false;
	if (!latest->prerelease.empty() && !betaUpdates)
		return false;
	return compareVersions(*latest, *cur) > 0;
}

std::optional<size_t> pickUpdate(std::string_view current, const std::vector<ReleaseInfo> &releases, bool betaUpdates)
{
	std::optional<size_t> best;
	std::optional<Version> bestVersion;
	for (size_t i = 0; i < releases.size(); ++i) {
		const ReleaseInfo &r = releases[i];
		if (r.draft || !isSafeReleaseTag(r.tag))
			continue;
		const auto v = parseVersion(r.tag);
		// GitHub's flag and the tag must agree: a "-beta" tag published as a
		// normal release, or the other way round, is treated as a pre-release.
		const bool pre = r.prerelease || !v->prerelease.empty();
		if (pre && !betaUpdates)
			continue;
		if (!isUpdateAvailable(current, r.tag, true))
			continue;
		if (!bestVersion || compareVersions(*v, *bestVersion) > 0) {
			best = i;
			bestVersion = v;
		}
	}
	return best;
}

bool hasAsset(const ReleaseInfo &release, std::string_view name)
{
	for (const std::string &a : release.assets)
		if (a == name)
			return true;
	return false;
}

std::string releaseAssetUrl(std::string_view tag, std::string_view asset)
{
	if (!isSafeReleaseTag(tag) || !isSafeAssetName(asset))
		return {};
	return std::string(kRepoDownloadPrefix) + std::string(tag) + "/" + std::string(asset);
}

bool isReleaseDownloadUrl(std::string_view url)
{
	if (url.substr(0, kRepoDownloadPrefix.size()) != kRepoDownloadPrefix)
		return false;
	const std::string_view rest = url.substr(kRepoDownloadPrefix.size());
	const size_t slash = rest.find('/');
	if (slash == std::string_view::npos)
		return false;
	const std::string_view tag = rest.substr(0, slash);
	const std::string_view asset = rest.substr(slash + 1);
	if (!isSafeReleaseTag(tag) || !isSafeAssetName(asset))
		return false;
	static const std::vector<std::string> github{"github.com"};
	return isAllowedHttpsUrl(url, github);
}

bool isReleaseRedirectUrl(std::string_view url)
{
	// GitHub serves release files from either host, depending on region and rollout.
	static const std::vector<std::string> storage{"objects.githubusercontent.com",
						      "release-assets.githubusercontent.com"};
	return isAllowedHttpsUrl(url, storage);
}

bool isSha256Hex(std::string_view text)
{
	if (text.size() != 64)
		return false;
	for (const char c : text)
		if (!std::isxdigit(static_cast<unsigned char>(c)))
			return false;
	return true;
}

std::string findChecksum(std::string_view text, std::string_view assetName)
{
	if (assetName.empty())
		return {};
	std::string found;
	size_t start = 0;
	while (start <= text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string_view::npos)
			end = text.size();
		std::string_view name, hex;
		if (parseChecksumLine(text.substr(start, end - start), name, hex) && name == assetName) {
			const std::string value = lowerHex(hex);
			if (!found.empty() && found != value)
				return {}; // listed twice with different values: trust neither
			found = value;
		}
		start = end + 1;
	}
	return found;
}

ChecksumVerdict verifyChecksum(std::string_view actualHex, std::string_view fromAsset, std::string_view fromNotes)
{
	const bool haveAsset = isSha256Hex(fromAsset);
	const bool haveNotes = isSha256Hex(fromNotes);
	if (!haveAsset && !haveNotes)
		return ChecksumVerdict::Missing;
	const std::string a = lowerHex(fromAsset);
	const std::string n = lowerHex(fromNotes);
	if (haveAsset && haveNotes && a != n)
		return ChecksumVerdict::Conflict;
	const std::string expected = haveAsset ? a : n;
	if (!isSha256Hex(actualHex))
		return ChecksumVerdict::Mismatch;
	// Compares every character, so the time taken does not depend on where
	// the first difference is.
	const std::string actual = lowerHex(actualHex);
	unsigned diff = 0;
	for (size_t i = 0; i < 64; ++i)
		diff |= static_cast<unsigned>(actual[i] ^ expected[i]);
	return diff == 0 ? ChecksumVerdict::Match : ChecksumVerdict::Mismatch;
}

UpdateBlock updateBlock(const LiveActivity &activity)
{
	if (activity.streaming || activity.extraOutputs)
		return UpdateBlock::Streaming;
	if (activity.recording)
		return UpdateBlock::Recording;
	return UpdateBlock::None;
}

} // namespace blufox
