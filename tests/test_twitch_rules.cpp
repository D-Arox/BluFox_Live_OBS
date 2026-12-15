// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "quality.hpp"

using namespace blufox;

static NamedQuality q(const char *name, Platform p, int kbps, int h, int fps)
{
	NamedQuality n;
	n.name = name;
	n.platform = p;
	n.video.bitrateKbps = kbps;
	n.video.height = h;
	n.video.width = h * 16 / 9;
	n.video.fps = fps;
	return n;
}

int main()
{
	// The design: Twitch 1080p60 6000, YouTube shares, Kick 936p60 4500 -> fine
	CHECK(twitchFirstViolations({q("Twitch", Platform::Twitch, 6000, 1080, 60),
				     q("YouTube", Platform::YouTube, 6000, 1080, 60),
				     q("Kick", Platform::Kick, 4500, 936, 60)})
		      .empty());

	// Higher resolution elsewhere
	{
		auto v = twitchFirstViolations({q("Twitch", Platform::Twitch, 6000, 936, 60),
						q("YouTube", Platform::YouTube, 6000, 1080, 60)});
		CHECK_EQ(v.size(), size_t(1));
		CHECK(!v.empty() && v[0] == "YouTube");
	}
	// Same resolution, more frames elsewhere
	CHECK_EQ(twitchFirstViolations(
			 {q("Twitch", Platform::Twitch, 6000, 1080, 30), q("Kick", Platform::Kick, 4000, 1080, 60)})
			 .size(),
		 size_t(1));
	// Same resolution and frames, more bitrate elsewhere
	CHECK_EQ(twitchFirstViolations({q("Twitch", Platform::Twitch, 6000, 1080, 60),
					q("YouTube", Platform::YouTube, 9000, 1080, 60),
					q("Custom", Platform::Custom, 8000, 1080, 60)})
			 .size(),
		 size_t(2));
	// Lower resolution with a higher bitrate is still not "better"
	CHECK(twitchFirstViolations(
		      {q("Twitch", Platform::Twitch, 6000, 1080, 60), q("YouTube", Platform::YouTube, 9000, 720, 60)})
		      .empty());
	// No Twitch: no rule
	CHECK(twitchFirstViolations({q("YouTube", Platform::YouTube, 9000, 1440, 60)}).empty());
	// Several Twitch outputs: compare with the best one
	CHECK(twitchFirstViolations({q("Twitch A", Platform::Twitch, 3000, 720, 30),
				     q("Twitch B", Platform::Twitch, 6000, 1080, 60),
				     q("YouTube", Platform::YouTube, 6000, 1080, 60)})
		      .empty());

	// The best Twitch output
	CHECK_EQ(bestTwitchIndex({q("YouTube", Platform::YouTube, 6000, 1080, 60)}), -1);
	CHECK_EQ(bestTwitchIndex({q("Twitch A", Platform::Twitch, 3000, 720, 30),
				  q("YouTube", Platform::YouTube, 6000, 1080, 60),
				  q("Twitch B", Platform::Twitch, 6000, 1080, 60)}),
		 2);

	// The OBS main stream can be the one above Twitch (OBS stream at 1440p60,
	// Twitch as a destination at 1080p60). The rule names it by its id, which
	// is empty for the main stream; the dock maps that to "OBS stream".
	{
		auto v = twitchFirstViolations(
			{q("", Platform::YouTube, 9000, 1440, 60), q("twitch-id", Platform::Twitch, 6000, 1080, 60)});
		CHECK_EQ(v.size(), size_t(1));
		CHECK(!v.empty() && v[0].empty());
	}

	// "Match Twitch" on a destination: Twitch 1080p60 6000, OBS output 1440p60.
	{
		const VideoSettings twitch{"h264", 6000, 1920, 1080, 60};
		MainEncoderInfo main;
		main.available = true;
		main.video = {"h264", 9000, 2560, 1440, 60};
		const TwitchMatch m = matchDestinationToTwitch(Platform::YouTube, "h264", twitch, main, 2560, 1440);
		CHECK_EQ(m.height, 1080);
		CHECK_EQ(m.bitrateKbps, 6000);
		CHECK(m.mode == EncoderMode::Auto);
		CHECK(!isHigherQuality(m.effective, twitch));
		CHECK_EQ(m.effective.width, 1920);
	}
	// Twitch has the main stream's settings: the destination keeps Auto and
	// shares the main encoder too, at no extra cost, and is no better than Twitch.
	{
		const VideoSettings twitch{"h264", 6000, 1920, 1080, 60};
		MainEncoderInfo main;
		main.available = true;
		main.video = twitch;
		const TwitchMatch m = matchDestinationToTwitch(Platform::YouTube, "h264", twitch, main, 1920, 1080);
		CHECK(m.mode == EncoderMode::Auto);
		CHECK(decideEncoder(Platform::YouTube, m.mode, {"h264", m.bitrateKbps, 1920, m.height, 60}, main)
			      .choice == EncoderChoice::ShareMain);
		CHECK(!isHigherQuality(m.effective, twitch));
	}
	// The destination's own encoder uses another codec (HEVC to YouTube): Auto
	// can't share, its own encoder gets Twitch's numbers.
	{
		const VideoSettings twitch{"h264", 6000, 1920, 1080, 60};
		MainEncoderInfo main;
		main.available = true;
		main.video = {"h264", 12000, 2560, 1440, 60};
		const TwitchMatch m = matchDestinationToTwitch(Platform::YouTube, "hevc", twitch, main, 2560, 1440);
		CHECK_EQ(m.effective.height, 1080);
		CHECK_EQ(m.effective.bitrateKbps, 6000);
		CHECK(!isHigherQuality(m.effective, twitch));
	}
	// A destination on a smaller base (e.g. 720p output) cannot go above it.
	{
		const VideoSettings twitch{"h264", 6000, 1920, 1080, 60};
		MainEncoderInfo main;
		main.available = true;
		main.video = {"h264", 3000, 1280, 720, 60};
		const TwitchMatch m = matchDestinationToTwitch(Platform::Kick, "h264", twitch, main, 1280, 720);
		CHECK_EQ(m.height, 720);
		CHECK(!isHigherQuality(m.effective, twitch));
	}

	// OBS's own stream not set up (Custom with an empty server)
	CHECK(mainStreamNeed(EncoderMode::Share, false, true, false, false) == MainStreamNeed::SharesEncoder);
	CHECK(mainStreamNeed(EncoderMode::Share, true, true, false, false) == MainStreamNeed::SharesEncoder);
	CHECK(mainStreamNeed(EncoderMode::Auto, true, true, false, false) == MainStreamNeed::StartsWithObs);
	CHECK(mainStreamNeed(EncoderMode::Own, true, true, false, false) == MainStreamNeed::StartsWithObs);
	CHECK(mainStreamNeed(EncoderMode::Auto, false, true, false, false) == MainStreamNeed::None);
	CHECK(mainStreamNeed(EncoderMode::Share, false, false, false, false) == MainStreamNeed::None); // other canvas
	CHECK(mainStreamNeed(EncoderMode::Share, true, true, true, false) == MainStreamNeed::None);
	CHECK(mainStreamNeed(EncoderMode::Share, true, true, false, true) == MainStreamNeed::None);

	// Combined chat detection
	const std::vector<std::string> prefixes{"/o/chat-combined-", "/o/abc123"};
	CHECK(isCombinedChatOverlay("https://live.blufox-studio.com/o/abc123", prefixes));
	CHECK(isCombinedChatOverlay("https://live.blufox-studio.com/o/abc123?scale=2", prefixes));
	CHECK(isCombinedChatOverlay("https://live.blufox-studio.com/o/chat-combined-xyz", prefixes));
	CHECK(!isCombinedChatOverlay("https://live.blufox-studio.com/o/other", prefixes));
	CHECK(!isCombinedChatOverlay("https://evil.example/o/abc123", prefixes));
	CHECK(!isCombinedChatOverlay("file:///C:/chat.html", prefixes));
	CHECK(!isCombinedChatOverlay("https://live.blufox-studio.com/o/abc123", {}));

	// Which platform is OBS's own stream?
	CHECK(detectPlatform("Twitch", "auto") == Platform::Twitch);
	CHECK(detectPlatform("", "rtmp://live.twitch.tv/app") == Platform::Twitch);
	CHECK(detectPlatform("YouTube - RTMPS", "") == Platform::YouTube);
	CHECK(detectPlatform("", "rtmps://fa723fc1b171.global-contribute.live-video.net/app") == Platform::Custom);
	CHECK(detectPlatform("Kick", "") == Platform::Kick);
	CHECK(detectPlatform("", "rtmp://example.org/live") == Platform::Custom);

	TEST_MAIN_END();
}
