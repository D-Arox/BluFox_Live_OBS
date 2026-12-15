// SPDX-License-Identifier: GPL-2.0-or-later
#include "version.hpp"

#include <vector>

namespace blufox {

namespace {

std::optional<int> parseNumber(std::string_view s)
{
	if (s.empty() || s.size() > 9)
		return std::nullopt;
	if (s.size() > 1 && s[0] == '0')
		return std::nullopt;
	int value = 0;
	for (const char c : s) {
		if (c < '0' || c > '9')
			return std::nullopt;
		value = value * 10 + (c - '0');
	}
	return value;
}

bool isIdentChar(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
}

std::vector<std::string_view> split(std::string_view s, char sep)
{
	std::vector<std::string_view> parts;
	size_t start = 0;
	while (true) {
		const size_t pos = s.find(sep, start);
		parts.push_back(s.substr(start, pos == std::string_view::npos ? std::string_view::npos : pos - start));
		if (pos == std::string_view::npos)
			break;
		start = pos + 1;
	}
	return parts;
}

bool isNumeric(std::string_view s)
{
	if (s.empty())
		return false;
	for (const char c : s)
		if (c < '0' || c > '9')
			return false;
	return true;
}

} // namespace

std::optional<Version> parseVersion(std::string_view text)
{
	if (text.size() > 64)
		return std::nullopt;
	if (!text.empty() && (text[0] == 'v' || text[0] == 'V'))
		text.remove_prefix(1);

	std::string_view core = text;
	std::string_view pre;
	const size_t dash = text.find('-');
	if (dash != std::string_view::npos) {
		core = text.substr(0, dash);
		pre = text.substr(dash + 1);
		if (pre.empty())
			return std::nullopt;
		for (const std::string_view ident : split(pre, '.')) {
			if (ident.empty())
				return std::nullopt;
			for (const char c : ident)
				if (!isIdentChar(c))
					return std::nullopt;
			if (isNumeric(ident) && ident.size() > 1 && ident[0] == '0')
				return std::nullopt;
		}
	}

	const std::vector<std::string_view> parts = split(core, '.');
	if (parts.size() != 3)
		return std::nullopt;
	const auto major = parseNumber(parts[0]);
	const auto minor = parseNumber(parts[1]);
	const auto patch = parseNumber(parts[2]);
	if (!major || !minor || !patch)
		return std::nullopt;

	Version v;
	v.major = *major;
	v.minor = *minor;
	v.patch = *patch;
	v.prerelease = std::string(pre);
	return v;
}

int compareVersions(const Version &a, const Version &b)
{
	if (a.major != b.major)
		return a.major < b.major ? -1 : 1;
	if (a.minor != b.minor)
		return a.minor < b.minor ? -1 : 1;
	if (a.patch != b.patch)
		return a.patch < b.patch ? -1 : 1;
	if (a.prerelease == b.prerelease)
		return 0;
	if (a.prerelease.empty())
		return 1;
	if (b.prerelease.empty())
		return -1;

	const auto pa = split(a.prerelease, '.');
	const auto pb = split(b.prerelease, '.');
	for (size_t i = 0; i < pa.size() && i < pb.size(); ++i) {
		const bool na = isNumeric(pa[i]);
		const bool nb = isNumeric(pb[i]);
		if (na && nb) {
			const int ia = *parseNumber(pa[i]);
			const int ib = *parseNumber(pb[i]);
			if (ia != ib)
				return ia < ib ? -1 : 1;
		} else if (na != nb) {
			return na ? -1 : 1;
		} else if (pa[i] != pb[i]) {
			return pa[i] < pb[i] ? -1 : 1;
		}
	}
	if (pa.size() == pb.size())
		return 0;
	return pa.size() < pb.size() ? -1 : 1;
}

bool isUpdateAvailable(std::string_view current, std::string_view latestTag)
{
	const auto cur = parseVersion(current);
	const auto latest = parseVersion(latestTag);
	if (!cur || !latest)
		return false;
	if (!latest->prerelease.empty() && cur->prerelease.empty())
		return false;
	return compareVersions(*latest, *cur) > 0;
}

bool isSafeReleaseTag(std::string_view tag)
{
	return parseVersion(tag).has_value();
}

std::string releasePageUrl(std::string_view tag)
{
	if (!isSafeReleaseTag(tag))
		return {};
	return "https://github.com/D-Arox/BluFox_Live_OBS/releases/tag/" + std::string(tag);
}

} // namespace blufox
