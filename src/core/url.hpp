// SPDX-License-Identifier: GPL-2.0-or-later
// Strict URL parsing for the security checks of BluFox Live for OBS.
// Pure C++17, no OBS or Qt dependency, so it is unit tested on its own.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace blufox {

struct ParsedUrl {
	bool ok = false;
	std::string scheme; // lowercase
	std::string host;   // lowercase, never empty when ok
	int port = -1;      // -1 when no port was given
	std::string path;   // starts with '/' or is empty
	std::string query;  // without the leading '?'
};

// Parses an absolute URL of the form scheme://host[:port][/path][?query][#fragment].
// Rejects user info ('@' in the authority), backslashes, whitespace, control
// characters, percent-encoded or bracketed hosts, empty labels and trailing dots.
ParsedUrl parseUrl(std::string_view url);

// True when 'host' is covered by 'pattern'. A pattern "*.example.com" covers
// "example.com" and any subdomain of it; any other pattern must match exactly.
bool hostMatchesPattern(std::string_view host, std::string_view pattern);

// The only check the HTTP client uses before it sends anything: https,
// port 443 (or none), and a host from the allowlist.
bool isAllowedHttpsUrl(std::string_view url, const std::vector<std::string> &allowlist);

// Hosts the BluFox API client may talk to.
const std::vector<std::string> &blufoxAllowlist();
// Hosts the update check may talk to (exactly one).
const std::vector<std::string> &updateCheckAllowlist();
// Hosts the dock may load the channel's profile picture from (exactly one:
// Twitch's image CDN). Image GETs only, never with the BluFox token.
const std::vector<std::string> &imageAllowlist();

// A BluFox Live overlay page as the scene builder accepts it for a browser
// source: https on *.blufox-studio.com (port 443), the path /o/<token> with a
// token of 20 to 128 letters, digits, '-' or '_', and no query other than
// "product=live", no fragment. Anything else never goes into OBS.
bool isLiveOverlayUrl(std::string_view url);

// One scene's page of an overlay (/o/<token>?scene=<id>, optionally with
// product=live): the box where that scene puts it. No other query fields.
bool isLiveSceneOverlayUrl(std::string_view url);

// The vertical picture's page of an overlay (/o/<token>?scene=<id>&format=vertical,
// optionally with product=live): only these query fields, format=vertical required.
bool isLiveVerticalOverlayUrl(std::string_view url);

// A scene's own-layers page (/o/layers/<workspace>/<signature>?scene=<id>[&format=vertical]).
// 'vertical': format=vertical is required; otherwise it must not be there.
bool isLiveLayersUrl(std::string_view url, bool vertical);
// A scene's screen page (Starting soon, BRB, Ending drawn in the channel's look):
// the same as a layers page under /o/screen/<workspace>/<signature>.
bool isLiveScreenUrl(std::string_view url, bool vertical);

// The BluFox token may only ever be sent to a URL on blufoxAllowlist(). The
// HTTP client refuses any request with a token to anywhere else.
bool mayCarryBluFoxToken(std::string_view url);

enum class IngestUrlStatus {
	Ok,           // rtmps:// with a host
	OkInsecure,   // rtmp:// with a host: works, but the key is sent unencrypted
	Empty,        // nothing entered
	BadScheme,    // not rtmp:// or rtmps://
	Malformed,    // could not be parsed
	NeedsSecure,  // the platform only accepts rtmps://
	LooksLikeKey, // no scheme and no dots: the user probably pasted the key here
};

IngestUrlStatus validateIngestUrl(std::string_view url, bool platformRequiresSecure);

} // namespace blufox
