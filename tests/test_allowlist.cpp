// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "url.hpp"

using namespace blufox;

int main()
{
	const auto &allow = blufoxAllowlist();

	// Allowed
	CHECK(isAllowedHttpsUrl("https://api.blufox-studio.com/api/v1/obs/device/code", allow));
	CHECK(isAllowedHttpsUrl("https://stream.blufox-studio.com/connect", allow));
	CHECK(isAllowedHttpsUrl("https://blufox-studio.com/", allow));
	CHECK(isAllowedHttpsUrl("https://API.BluFox-Studio.com/api", allow));
	CHECK(isAllowedHttpsUrl("https://api.blufox-studio.com:443/x", allow));
	CHECK(isAllowedHttpsUrl("https://a.b.blufox-studio.com", allow));

	// Wrong scheme or port
	CHECK(!isAllowedHttpsUrl("http://api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("ftp://api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com:8443/", allow));
	CHECK(!isAllowedHttpsUrl("//api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("api.blufox-studio.com", allow));

	// Look-alike hosts
	CHECK(!isAllowedHttpsUrl("https://evilblufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://blufox-studio.com.evil.example/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.co/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com./", allow));
	CHECK(!isAllowedHttpsUrl("https://xn--blufox-studio.com/", allow));

	// Tricks with user info, escapes and odd characters
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com@evil.example/", allow));
	CHECK(!isAllowedHttpsUrl("https://evil.example@api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://evil.example\\@api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://evil.example\\.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://api%2eblufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://[::1]/", allow));
	CHECK(!isAllowedHttpsUrl("https://127.0.0.1/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com /", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com\n.evil/", allow));
	CHECK(!isAllowedHttpsUrl("https://api..blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://-api.blufox-studio.com/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com:0/", allow));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com:/", allow));
	CHECK(!isAllowedHttpsUrl("", allow));

	// The fragment and query never change the host
	CHECK(isAllowedHttpsUrl("https://api.blufox-studio.com/a?next=https://evil.example#x", allow));
	CHECK(!isAllowedHttpsUrl("https://evil.example/#https://api.blufox-studio.com", allow));
	CHECK(!isAllowedHttpsUrl("https://evil.example?api.blufox-studio.com", allow));

	// The update check allowlist is exactly api.github.com
	const auto &gh = updateCheckAllowlist();
	CHECK(isAllowedHttpsUrl("https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases/latest", gh));
	CHECK(!isAllowedHttpsUrl("https://github.com/", gh));
	CHECK(!isAllowedHttpsUrl("https://objects.githubusercontent.com/", gh));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com/", gh));
	CHECK(!isAllowedHttpsUrl("https://api.github.com/", allow));

	// Pattern semantics
	CHECK(hostMatchesPattern("x.blufox-studio.com", "*.blufox-studio.com"));
	CHECK(!hostMatchesPattern("xblufox-studio.com", "*.blufox-studio.com"));
	CHECK(hostMatchesPattern("api.github.com", "api.github.com"));
	CHECK(!hostMatchesPattern("x.api.github.com", "api.github.com"));

	// Parser details
	const ParsedUrl p = parseUrl("HTTPS://Api.BluFox-Studio.com:443/api/v1?x=1#frag");
	CHECK(p.ok);
	CHECK_EQ(p.scheme, std::string("https"));
	CHECK_EQ(p.host, std::string("api.blufox-studio.com"));
	CHECK_EQ(p.port, 443);
	CHECK_EQ(p.path, std::string("/api/v1"));
	CHECK_EQ(p.query, std::string("x=1"));

	// Ingest server checks
	CHECK(validateIngestUrl("rtmps://a.rtmp.youtube.com/live2", false) == IngestUrlStatus::Ok);
	CHECK(validateIngestUrl("  rtmps://a.rtmp.youtube.com/live2  ", false) == IngestUrlStatus::Ok);
	CHECK(validateIngestUrl("rtmp://live.twitch.tv/app", false) == IngestUrlStatus::OkInsecure);
	CHECK(validateIngestUrl("rtmp://x.live-video.net/app", true) == IngestUrlStatus::NeedsSecure);
	CHECK(validateIngestUrl("", false) == IngestUrlStatus::Empty);
	CHECK(validateIngestUrl("live_123456_abcdef", false) == IngestUrlStatus::LooksLikeKey);
	CHECK(validateIngestUrl("https://a.rtmp.youtube.com/live2", false) == IngestUrlStatus::BadScheme);
	CHECK(validateIngestUrl("rtmps://user:pw@host/app", false) == IngestUrlStatus::Malformed);

	// The image host: exactly Twitch's CDN, https on 443 only
	const auto &images = imageAllowlist();
	CHECK(isAllowedHttpsUrl("https://static-cdn.jtvnw.net/jtv_user_pictures/abc-profile_image-300x300.png",
				images));
	CHECK(!isAllowedHttpsUrl("http://static-cdn.jtvnw.net/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://static-cdn.jtvnw.net:8443/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://evil.static-cdn.jtvnw.net/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://jtvnw.net/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://static-cdn.jtvnw.net.evil.example/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://static-cdn.jtvnw.net@evil.example/x.png", images));
	CHECK(!isAllowedHttpsUrl("https://api.blufox-studio.com/x.png", images));

	// The BluFox token never goes to the image host (or anywhere but BluFox)
	CHECK(mayCarryBluFoxToken("https://api.blufox-studio.com/api/v1/obs/channel"));
	CHECK(!mayCarryBluFoxToken("https://static-cdn.jtvnw.net/x.png"));
	CHECK(!mayCarryBluFoxToken("https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases/latest"));
	CHECK(!mayCarryBluFoxToken("http://api.blufox-studio.com/"));

	TEST_MAIN_END();
}
