// SPDX-License-Identifier: GPL-2.0-or-later
#include "presets.hpp"
#include "url.hpp"

#include <initializer_list>

namespace blufox {

namespace {

bool isAlnum(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isDigit(char c)
{
	return c >= '0' && c <= '9';
}

std::string_view trim(std::string_view s)
{
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
		s.remove_prefix(1);
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
		s.remove_suffix(1);
	return s;
}

// live_<digits>_<letters and digits>
bool looksLikeTwitchKey(std::string_view k)
{
	if (k.substr(0, 5) != "live_")
		return false;
	size_t i = 5;
	size_t digits = 0;
	while (i < k.size() && isDigit(k[i])) {
		++i;
		++digits;
	}
	if (digits == 0 || i >= k.size() || k[i] != '_')
		return false;
	++i;
	if (i >= k.size())
		return false;
	for (; i < k.size(); ++i)
		if (!isAlnum(k[i]))
			return false;
	return true;
}

// xxxx-xxxx-xxxx-xxxx or xxxx-xxxx-xxxx-xxxx-xxxx
bool looksLikeYouTubeKey(std::string_view k)
{
	size_t groups = 0;
	size_t len = 0;
	for (const char c : k) {
		if (c == '-') {
			if (len != 4)
				return false;
			++groups;
			len = 0;
			continue;
		}
		if (!isAlnum(c))
			return false;
		++len;
	}
	if (len != 4)
		return false;
	++groups;
	return groups == 4 || groups == 5;
}

// sk_<region>_<letters and digits>, e.g. sk_us-west-2_AbC123
bool looksLikeKickKey(std::string_view k)
{
	if (k.substr(0, 3) != "sk_")
		return false;
	const size_t second = k.find('_', 3);
	if (second == std::string_view::npos || second == 3 || second + 1 >= k.size())
		return false;
	for (size_t i = 3; i < second; ++i)
		if (!isAlnum(k[i]) && k[i] != '-')
			return false;
	for (size_t i = second + 1; i < k.size(); ++i)
		if (!isAlnum(k[i]))
			return false;
	return true;
}

} // namespace

KeyCheck checkStreamKey(Platform platform, std::string_view key)
{
	key = trim(key);
	if (key.empty())
		return KeyCheck::Empty;
	if (key.size() > 512)
		return KeyCheck::TooLong;
	if (key.find("://") != std::string_view::npos)
		return KeyCheck::LooksLikeUrl;
	for (const char c : key) {
		const auto uc = static_cast<unsigned char>(c);
		if (uc <= 0x20 || uc == 0x7f)
			return KeyCheck::HasWhitespace;
	}
	switch (platform) {
	case Platform::Twitch:
		return looksLikeTwitchKey(key) ? KeyCheck::Ok : KeyCheck::UnexpectedShape;
	case Platform::YouTube:
		return looksLikeYouTubeKey(key) ? KeyCheck::Ok : KeyCheck::UnexpectedShape;
	case Platform::Kick:
		return looksLikeKickKey(key) ? KeyCheck::Ok : KeyCheck::UnexpectedShape;
	case Platform::Custom:
		break;
	}
	return KeyCheck::Ok;
}

ServerHostCheck checkServerHost(Platform platform, std::string_view serverUrl)
{
	const ParsedUrl url = parseUrl(trim(serverUrl));
	if (!url.ok)
		return ServerHostCheck::Invalid;
	auto any = [&](std::initializer_list<const char *> patterns) {
		for (const char *p : patterns)
			if (hostMatchesPattern(url.host, p))
				return ServerHostCheck::Ok;
		return ServerHostCheck::UnexpectedHost;
	};
	switch (platform) {
	case Platform::Twitch:
		return any({"*.twitch.tv", "*.contribute.live-video.net"});
	case Platform::YouTube:
		return any({"*.youtube.com"});
	case Platform::Kick:
		return any({"*.live-video.net", "*.kick.com"});
	case Platform::Custom:
		break;
	}
	return ServerHostCheck::Ok;
}

bool warnInsecureServer(Platform platform, std::string_view serverUrl)
{
	const std::string_view server = trim(serverUrl);
	if (validateIngestUrl(server, false) != IngestUrlStatus::OkInsecure)
		return false;
	const std::string_view known = platformInfo(platform).defaultServer;
	if (!known.empty() && server == known)
		return false;
	if (platform == Platform::Twitch && checkServerHost(Platform::Twitch, server) == ServerHostCheck::Ok)
		return false;
	return true;
}

} // namespace blufox
