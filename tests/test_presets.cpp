// SPDX-License-Identifier: GPL-2.0-or-later
// Presets for Twitch, YouTube (RTMPS), Kick (RTMPS, 8000 kbps) and Custom,
// including Twitch and Kick configured together.
#include "check.hpp"
#include "presets.hpp"
#include "quality.hpp"
#include "url.hpp"

using namespace blufox;

int main()
{
	// Preset data
	// YouTube's primary RTMPS ingest exactly as OBS's services.json lists it.
	CHECK_EQ(std::string(platformInfo(Platform::YouTube).defaultServer),
		 std::string("rtmps://a.rtmps.youtube.com:443/live2"));
	CHECK(platformInfo(Platform::Kick).requiresSecure);
	CHECK_EQ(platformInfo(Platform::Kick).maxBitrateKbps, 8000);
	CHECK(std::string(platformInfo(Platform::Kick).defaultServer).empty()); // each Kick channel has its own
	CHECK(validateIngestUrl(platformInfo(Platform::Twitch).defaultServer, false) != IngestUrlStatus::Malformed);
	CHECK(validateIngestUrl(platformInfo(Platform::YouTube).defaultServer, false) == IngestUrlStatus::Ok);
	// Every prefilled server passes our own checks without a warning. An empty
	// default is only allowed where each channel has its own server (Kick) or
	// there is nothing to know (Custom).
	for (Platform p : allPlatforms()) {
		const PlatformInfo &info = platformInfo(p);
		const std::string server = info.defaultServer;
		if (server.empty()) {
			CHECK(p == Platform::Kick || p == Platform::Custom);
			continue;
		}
		const IngestUrlStatus status = validateIngestUrl(server, info.requiresSecure);
		CHECK(status == IngestUrlStatus::Ok || status == IngestUrlStatus::OkInsecure);
		CHECK(checkServerHost(p, server) == ServerHostCheck::Ok);
		CHECK(!warnInsecureServer(p, server));
	}
	CHECK(!warnInsecureServer(Platform::Twitch, "  rtmp://live.twitch.tv/app  "));
	// Twitch's regional ingests as OBS lists them (rtmp:// only) are not scary either...
	CHECK(!warnInsecureServer(Platform::Twitch, "rtmp://euc10.contribute.live-video.net/app/"));
	// ...but rtmp:// elsewhere still is.
	CHECK(warnInsecureServer(Platform::Custom, "rtmp://my.server.example/live"));
	CHECK(warnInsecureServer(Platform::YouTube, "rtmp://a.rtmp.youtube.com/live2"));
	CHECK(warnInsecureServer(Platform::Twitch, "rtmp://my.server.example/app"));
	CHECK(!warnInsecureServer(Platform::Custom, "rtmps://my.server.example/live"));
	CHECK(!warnInsecureServer(Platform::Custom, "not a url"));

	for (Platform p : allPlatforms()) {
		const std::string help = platformInfo(p).keyHelpUrl;
		CHECK(help.empty() || isAllowedHttpsUrl(help, {"*.twitch.tv", "*.google.com", "*.kick.com"}));
	}

	// Key shapes
	CHECK(checkStreamKey(Platform::Twitch, "live_123456789_AbCdEf0123") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::Twitch, " live_123456789_AbCdEf0123\n") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::Twitch, "abcd-efgh-ijkl-mnop") == KeyCheck::UnexpectedShape);
	CHECK(checkStreamKey(Platform::YouTube, "abcd-efgh-ijkl-mnop") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::YouTube, "abcd-efgh-ijkl-mnop-qrst") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::YouTube, "abcd-efgh-ijkl") == KeyCheck::UnexpectedShape);
	CHECK(checkStreamKey(Platform::Kick, "sk_us-west-2_AbC123xyz") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::Kick, "live_123_abc") == KeyCheck::UnexpectedShape);
	CHECK(checkStreamKey(Platform::Custom, "anything-goes_123") == KeyCheck::Ok);
	CHECK(checkStreamKey(Platform::Custom, "") == KeyCheck::Empty);
	CHECK(checkStreamKey(Platform::Kick, "sk_us-west-2 _abc") == KeyCheck::HasWhitespace);
	CHECK(checkStreamKey(Platform::YouTube, "rtmps://a.rtmp.youtube.com/live2") == KeyCheck::LooksLikeUrl);
	CHECK(checkStreamKey(Platform::Custom, std::string(600, 'a')) == KeyCheck::TooLong);
	CHECK(!isBlocking(KeyCheck::Ok));
	CHECK(!isBlocking(KeyCheck::UnexpectedShape));
	CHECK(isBlocking(KeyCheck::HasWhitespace));

	// Server hosts
	CHECK(checkServerHost(Platform::Twitch, "rtmp://live.twitch.tv/app") == ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::Twitch, "rtmp://fra05.contribute.live-video.net/app") == ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::YouTube, "rtmps://a.rtmp.youtube.com/live2") == ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::YouTube, "rtmps://a.rtmps.youtube.com:443/live2") == ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::Kick, "rtmps://fa723fc1b171.global-contribute.live-video.net/app") ==
	      ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::Kick, "rtmps://a.rtmp.youtube.com/live2") == ServerHostCheck::UnexpectedHost);
	CHECK(checkServerHost(Platform::YouTube, "rtmp://live.twitch.tv/app") == ServerHostCheck::UnexpectedHost);
	CHECK(checkServerHost(Platform::Custom, "rtmp://my.server.example/live") == ServerHostCheck::Ok);
	CHECK(checkServerHost(Platform::Custom, "not a url") == ServerHostCheck::Invalid);

	// Twitch (main, 1080p60 6000) and Kick together: Kick must use RTMPS and
	// stay within 8000 kbps; it shares the encoder when the settings match.
	{
		const std::string kickServer = "rtmps://fa723fc1b171.global-contribute.live-video.net/app";
		CHECK(validateIngestUrl(kickServer, true) == IngestUrlStatus::Ok);
		CHECK(validateIngestUrl("rtmp://fa723fc1b171.global-contribute.live-video.net/app", true) ==
		      IngestUrlStatus::NeedsSecure);

		MainEncoderInfo twitch;
		twitch.available = true;
		twitch.video = {"h264", 6000, 1920, 1080, 60};
		auto same = decideEncoder(Platform::Kick, EncoderMode::Auto, twitch.video, twitch);
		CHECK(same.choice == EncoderChoice::ShareMain);

		// A partner-level Twitch bitrate above Kick's limit: Kick gets its own, capped encoder.
		MainEncoderInfo high = twitch;
		high.video.bitrateKbps = 8500;
		auto capped = decideEncoder(Platform::Kick, EncoderMode::Auto, high.video, high);
		CHECK(capped.choice == EncoderChoice::OwnEncoder);
		CHECK_EQ(capped.effective.bitrateKbps, 8000);

		// And Twitch stays the best quality.
		CHECK(twitchFirstViolations(
			      {{"Twitch", Platform::Twitch, high.video}, {"Kick", Platform::Kick, capped.effective}})
			      .empty());
	}

	TEST_MAIN_END();
}
