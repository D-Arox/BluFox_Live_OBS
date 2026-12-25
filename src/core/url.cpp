// SPDX-License-Identifier: GPL-2.0-or-later
#include "url.hpp"

#include <algorithm>
#include <cctype>

namespace blufox {

namespace {

char lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string toLower(std::string_view s)
{
	std::string out(s);
	std::transform(out.begin(), out.end(), out.begin(), lower);
	return out;
}

bool isSchemeChar(char c, bool first)
{
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return true;
	if (first)
		return false;
	return (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.';
}

bool isHostChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

bool validHost(const std::string &host)
{
	if (host.empty() || host.size() > 253)
		return false;
	if (host.front() == '.' || host.back() == '.')
		return false;
	size_t labelLen = 0;
	for (size_t i = 0; i < host.size(); ++i) {
		const char c = host[i];
		if (!isHostChar(c))
			return false;
		if (c == '.') {
			if (labelLen == 0)
				return false;
			labelLen = 0;
			continue;
		}
		if (c == '-' && (labelLen == 0 || i + 1 == host.size() || host[i + 1] == '.'))
			return false;
		if (++labelLen > 63)
			return false;
	}
	return true;
}

} // namespace

ParsedUrl parseUrl(std::string_view url)
{
	ParsedUrl result;
	if (url.empty() || url.size() > 2048)
		return result;
	for (const char c : url) {
		const auto uc = static_cast<unsigned char>(c);
		if (uc <= 0x20 || uc == 0x7f || uc >= 0x80 || c == '\\')
			return result;
	}

	const size_t schemeEnd = url.find("://");
	if (schemeEnd == std::string_view::npos || schemeEnd == 0)
		return result;
	for (size_t i = 0; i < schemeEnd; ++i) {
		if (!isSchemeChar(url[i], i == 0))
			return result;
	}
	result.scheme = toLower(url.substr(0, schemeEnd));

	std::string_view rest = url.substr(schemeEnd + 3);
	const size_t authorityEnd = rest.find_first_of("/?#");
	const std::string_view authority = rest.substr(0, authorityEnd);
	rest = authorityEnd == std::string_view::npos ? std::string_view() : rest.substr(authorityEnd);

	if (authority.empty() || authority.find('@') != std::string_view::npos ||
	    authority.find('[') != std::string_view::npos || authority.find('%') != std::string_view::npos)
		return result;

	std::string_view hostPart = authority;
	const size_t colon = authority.find(':');
	if (colon != std::string_view::npos) {
		hostPart = authority.substr(0, colon);
		const std::string_view portPart = authority.substr(colon + 1);
		if (portPart.empty() || portPart.size() > 5)
			return result;
		int port = 0;
		for (const char c : portPart) {
			if (c < '0' || c > '9')
				return result;
			port = port * 10 + (c - '0');
		}
		if (port < 1 || port > 65535)
			return result;
		result.port = port;
	}

	result.host = toLower(hostPart);
	if (!validHost(result.host))
		return result;

	const size_t fragment = rest.find('#');
	if (fragment != std::string_view::npos)
		rest = rest.substr(0, fragment);
	const size_t query = rest.find('?');
	if (query != std::string_view::npos) {
		result.query = std::string(rest.substr(query + 1));
		rest = rest.substr(0, query);
	}
	result.path = std::string(rest);
	result.ok = true;
	return result;
}

bool hostMatchesPattern(std::string_view host, std::string_view pattern)
{
	if (host.empty() || pattern.empty())
		return false;
	const std::string h = toLower(host);
	const std::string p = toLower(pattern);
	if (p.size() > 2 && p[0] == '*' && p[1] == '.') {
		const std::string base = p.substr(2);
		if (h == base)
			return true;
		const std::string suffix = "." + base;
		return h.size() > suffix.size() && h.compare(h.size() - suffix.size(), suffix.size(), suffix) == 0;
	}
	return h == p;
}

bool isAllowedHttpsUrl(std::string_view url, const std::vector<std::string> &allowlist)
{
	const ParsedUrl parsed = parseUrl(url);
	if (!parsed.ok || parsed.scheme != "https")
		return false;
	if (parsed.port != -1 && parsed.port != 443)
		return false;
	return std::any_of(allowlist.begin(), allowlist.end(),
			   [&](const std::string &pattern) { return hostMatchesPattern(parsed.host, pattern); });
}

const std::vector<std::string> &blufoxAllowlist()
{
	static const std::vector<std::string> list{"*.blufox-studio.com"};
	return list;
}

const std::vector<std::string> &updateCheckAllowlist()
{
	static const std::vector<std::string> list{"api.github.com"};
	return list;
}

const std::vector<std::string> &imageAllowlist()
{
	static const std::vector<std::string> list{"static-cdn.jtvnw.net"};
	return list;
}

bool mayCarryBluFoxToken(std::string_view url)
{
	return isAllowedHttpsUrl(url, blufoxAllowlist());
}

bool isLiveOverlayUrl(std::string_view url)
{
	if (url.size() > 512 || url.find('#') != std::string_view::npos)
		return false;
	if (!isAllowedHttpsUrl(url, blufoxAllowlist()))
		return false;
	const ParsedUrl u = parseUrl(url);
	if (!u.ok || (!u.query.empty() && u.query != "product=live"))
		return false;
	constexpr std::string_view prefix = "/o/";
	if (u.path.compare(0, prefix.size(), prefix) != 0)
		return false;
	const std::string token = u.path.substr(prefix.size());
	if (token.size() < 20 || token.size() > 128)
		return false;
	for (char c : token)
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
		      c == '_'))
			return false;
	return true;
}

namespace {

bool idChars(std::string_view s, size_t min, size_t max)
{
	if (s.size() < min || s.size() > max)
		return false;
	for (char c : s)
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
		      c == '_'))
			return false;
	return true;
}

bool sceneId(std::string_view v)
{
	if (v == "game" || v == "chatting" || v == "starting" || v == "brb" || v == "ending")
		return true;
	if (v.size() < 3 || v.size() > 18 || v.substr(0, 2) != "c-")
		return false;
	for (char c : v.substr(2))
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
			return false;
	return true;
}

// The query of a scene page: product=live, scene=<id> and format=vertical, each at most
// once and nothing else; scene is required, format=vertical as asked.
bool sceneQuery(std::string_view query, bool vertical)
{
	bool scene = false, format = false, product = false;
	size_t start = 0;
	while (start <= query.size()) {
		size_t end = query.find('&', start);
		if (end == std::string_view::npos)
			end = query.size();
		const std::string_view part = query.substr(start, end - start);
		if (part == "product=live" && !product)
			product = true;
		else if (part == "format=vertical" && !format)
			format = true;
		else if (part.substr(0, 6) == "scene=" && !scene && sceneId(part.substr(6)))
			scene = true;
		else
			return false;
		start = end + 1;
	}
	return scene && format == vertical;
}

bool livePage(std::string_view url, ParsedUrl *out)
{
	if (url.size() > 512 || url.find('#') != std::string_view::npos)
		return false;
	if (!isAllowedHttpsUrl(url, blufoxAllowlist()))
		return false;
	*out = parseUrl(url);
	return out->ok;
}

} // namespace

namespace {

bool sceneOverlayPage(std::string_view url, bool vertical)
{
	ParsedUrl u;
	if (!livePage(url, &u) || !sceneQuery(u.query, vertical))
		return false;
	constexpr std::string_view prefix = "/o/";
	if (u.path.compare(0, prefix.size(), prefix) != 0)
		return false;
	return idChars(std::string_view(u.path).substr(prefix.size()), 20, 128);
}

} // namespace

bool isLiveSceneOverlayUrl(std::string_view url)
{
	return sceneOverlayPage(url, false);
}

bool isLiveVerticalOverlayUrl(std::string_view url)
{
	return sceneOverlayPage(url, true);
}

namespace {

bool signedScenePage(std::string_view url, bool vertical, std::string_view prefix)
{
	ParsedUrl u;
	if (!livePage(url, &u) || !sceneQuery(u.query, vertical))
		return false;
	if (u.path.compare(0, prefix.size(), prefix) != 0)
		return false;
	const std::string_view rest = std::string_view(u.path).substr(prefix.size());
	const size_t slash = rest.find('/');
	if (slash == std::string_view::npos)
		return false;
	return idChars(rest.substr(0, slash), 1, 40) && idChars(rest.substr(slash + 1), 16, 64);
}

} // namespace

bool isLiveLayersUrl(std::string_view url, bool vertical)
{
	return signedScenePage(url, vertical, "/o/layers/");
}

bool isLiveScreenUrl(std::string_view url, bool vertical)
{
	return signedScenePage(url, vertical, "/o/screen/");
}

IngestUrlStatus validateIngestUrl(std::string_view url, bool platformRequiresSecure)
{
	size_t start = 0;
	size_t end = url.size();
	while (start < end && std::isspace(static_cast<unsigned char>(url[start])))
		++start;
	while (end > start && std::isspace(static_cast<unsigned char>(url[end - 1])))
		--end;
	url = url.substr(start, end - start);

	if (url.empty())
		return IngestUrlStatus::Empty;
	if (url.find("://") == std::string_view::npos) {
		if (url.find('.') == std::string_view::npos && url.find('/') == std::string_view::npos)
			return IngestUrlStatus::LooksLikeKey;
		return IngestUrlStatus::BadScheme;
	}
	const ParsedUrl parsed = parseUrl(url);
	if (!parsed.ok)
		return IngestUrlStatus::Malformed;
	if (parsed.scheme == "rtmps")
		return IngestUrlStatus::Ok;
	if (parsed.scheme == "rtmp")
		return platformRequiresSecure ? IngestUrlStatus::NeedsSecure : IngestUrlStatus::OkInsecure;
	return IngestUrlStatus::BadScheme;
}

} // namespace blufox
