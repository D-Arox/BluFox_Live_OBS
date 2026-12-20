// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "quality.hpp"

using namespace blufox;

static OutputLoad load(const char *name, Platform p, int video, int height, bool isMain = false)
{
	OutputLoad o;
	o.name = name;
	o.platform = p;
	o.videoKbps = video;
	o.audioKbps = 160;
	o.height = height;
	o.isMain = isMain;
	return o;
}

static VideoSettings video(int kbps, int width, int height, int fps = 60, const char *codec = "h264")
{
	VideoSettings v;
	v.codec = codec;
	v.bitrateKbps = kbps;
	v.width = width;
	v.height = height;
	v.fps = fps;
	return v;
}

static GoLiveDestination destination(const char *id, Platform p, const VideoSettings &wanted,
				     EncoderMode mode = EncoderMode::Auto)
{
	GoLiveDestination d;
	d.id = id;
	d.name = id;
	d.platform = p;
	d.wanted = wanted;
	d.mode = mode;
	return d;
}

int main()
{
	const std::vector<OutputLoad> design{load("Twitch", Platform::Twitch, 6000, 1080, true),
					     load("YouTube", Platform::YouTube, 6000, 1080),
					     load("Kick", Platform::Kick, 4500, 936)};
	CHECK_EQ(totalUploadKbps(design), 16980);

	CHECK(assessUpload(design, 0).verdict == UploadVerdict::Unknown);
	CHECK(assessUpload(design, 40000).verdict == UploadVerdict::Ok);
	CHECK(assessUpload(design, 20000).verdict == UploadVerdict::Tight);

	const auto low = assessUpload(design, 10000);
	CHECK(low.verdict == UploadVerdict::TooLow);
	// YouTube is the most expensive extra destination; never Twitch.
	CHECK_EQ(low.suggestLowerIndex, 1);
	CHECK_EQ(low.suggestHeight, 720);
	CHECK_EQ(low.suggestBitrateKbps, 3000);

	// A clean upload test is a lower bound: what it carried fits (with a 5 %
	// tolerance), above it nothing is known. Never Tight or TooLow.
	CHECK(uploadVerdict(5800, 6900, UploadBound::AtLeast) == UploadVerdict::Ok);
	CHECK(uploadVerdict(6900, 6900, UploadBound::AtLeast) == UploadVerdict::Ok);
	CHECK(uploadVerdict(7245, 6900, UploadBound::AtLeast) == UploadVerdict::Ok);
	CHECK(uploadVerdict(7246, 6900, UploadBound::AtLeast) == UploadVerdict::Unknown);
	CHECK(uploadVerdict(16980, 9000, UploadBound::AtLeast) == UploadVerdict::Unknown);
	CHECK(uploadVerdict(5800, 0, UploadBound::AtLeast) == UploadVerdict::Unknown);
	// The same figure as the line's limit: 84 % is tight
	CHECK(uploadVerdict(5800, 6900) == UploadVerdict::Tight);
	CHECK(uploadVerdict(7500, 10000) == UploadVerdict::Ok);
	CHECK(uploadVerdict(7501, 10000) == UploadVerdict::Tight);
	CHECK(uploadVerdict(9000, 10000) == UploadVerdict::Tight);
	CHECK(uploadVerdict(9001, 10000) == UploadVerdict::TooLow);
	{
		const auto atLeast = assessUpload(design, 9000, UploadBound::AtLeast);
		CHECK(atLeast.verdict == UploadVerdict::Unknown);
		CHECK_EQ(atLeast.suggestLowerIndex, -1); // nothing to lower: nothing is known
		CHECK(assessUpload(design, 17000, UploadBound::AtLeast).verdict == UploadVerdict::Ok);
	}

	// OBS's own Twitch stream above Twitch's guidelines (1080p60)
	{
		VideoSettings v;
		v.height = 1440;
		v.fps = 60;
		CHECK(twitchMainAboveGuidelines(v, false));
		CHECK(!twitchMainAboveGuidelines(v, true)); // Enhanced Broadcasting: Twitch decides
		v.height = 1080;
		CHECK(!twitchMainAboveGuidelines(v, false));
		v.fps = 120;
		CHECK(twitchMainAboveGuidelines(v, false));
		v.height = 720;
		v.fps = 60;
		CHECK(!twitchMainAboveGuidelines(v, false));
	}

	// "Not now" on that note: per height and frame rate, until OBS changes
	{
		VideoSettings q1440;
		q1440.height = 1440;
		q1440.fps = 60;
		VideoSettings q1080 = q1440;
		q1080.height = 1080;
		VideoSettings q1440at30 = q1440;
		q1440at30.fps = 30;
		VideoSettings unread;

		QualityNoteDismissal d;
		CHECK(!d.active());
		CHECK(!d.hides(q1440)); // nothing dismissed yet
		d.dismiss(q1440);
		CHECK(d.active());
		CHECK(d.hides(q1440));
		CHECK(d.hides(q1440));  // stays hidden on every check
		CHECK(d.hides(unread)); // OBS not read yet: no change
		CHECK(d.hides(q1440));
		CHECK(!d.hides(q1440at30)); // another frame rate is a change
		CHECK(!d.active());
		CHECK(!d.hides(q1440)); // and back again: the note shows again

		d.dismiss(q1440);
		CHECK(!d.hides(q1080)); // lowered: over
		CHECK(!d.hides(q1440)); // raised again later: shows again

		d.dismiss(unread); // a dismissal without a setting hides nothing
		CHECK(!d.active());
		CHECK(!d.hides(q1440));
	}

	// Nothing left to lower
	const auto none = assessUpload(
		{load("Twitch", Platform::Twitch, 6000, 1080, true), load("Kick", Platform::Kick, 3000, 720)}, 3000);
	CHECK(none.verdict == UploadVerdict::TooLow);
	CHECK_EQ(none.suggestLowerIndex, -1);

	// Negative numbers never reduce the total
	OutputLoad bad = load("Custom", Platform::Custom, -500, 720);
	bad.audioKbps = -1;
	CHECK_EQ(totalUploadKbps({bad}), 0);

	CHECK_EQ(recommendedBitrateKbps(1080, 60), 6000);
	CHECK_EQ(recommendedBitrateKbps(720, 30), 2500);

	// Per platform: Twitch never above 6000, YouTube from its own table.
	CHECK_EQ(recommendedBitrateKbps(Platform::Twitch, 1080, 60), 6000);
	CHECK_EQ(recommendedBitrateKbps(Platform::Twitch, 1440, 60), 6000);
	CHECK_EQ(recommendedBitrateKbps(Platform::Twitch, 720, 30), 3000);
	CHECK_EQ(recommendedBitrateKbps(Platform::YouTube, 1440, 60), 8000);
	CHECK_EQ(recommendedBitrateKbps(Platform::YouTube, 1080, 60), 6000);
	CHECK_EQ(recommendedBitrateKbps(Platform::YouTube, 2160, 30), 11000);
	CHECK_EQ(recommendedBitrateKbps(Platform::Kick, 1440, 60), 8000); // Kick's limit
	CHECK_EQ(recommendedBitrateKbps(Platform::Custom, 1440, 60), 12000);
	for (Platform p : allPlatforms())
		for (int h : {360, 480, 720, 1080, 1440, 2160})
			for (int fps : {30, 60}) {
				const int kbps = recommendedBitrateKbps(p, h, fps);
				CHECK(kbps > 0 && kbps <= platformInfo(p).maxBitrateKbps);
				CHECK(kbps >= recommendedBitrateKbps(p, h, 30));
			}

	// A new destination: never OBS's 2500 default at 1440p60 or 1080p60.
	CHECK_EQ(defaultBitrateKbps(Platform::YouTube, 1440, 60, 2500), 8000);
	CHECK_EQ(defaultBitrateKbps(Platform::Kick, 1080, 60, 2500), 6000);
	// The main stream's bitrate when it is good enough, so the encoder can be shared.
	CHECK_EQ(defaultBitrateKbps(Platform::YouTube, 1080, 60, 9000), 9000);
	CHECK_EQ(defaultBitrateKbps(Platform::Kick, 1080, 60, 9000), 6000); // above Kick's 8000
	CHECK_EQ(defaultBitrateKbps(Platform::Twitch, 1080, 60, 8000), 6000);
	CHECK_EQ(defaultBitrateKbps(Platform::Twitch, 1080, 60, 6000), 6000);

	// The dock's figure: the plan while nothing is live...
	{
		std::vector<OutputLoad> outputs = design;
		UploadFigure f = uploadFigure(outputs);
		CHECK(!f.live);
		CHECK_EQ(f.kbps, 16980);
		// ...and only what runs while live.
		outputs[0].running = true;
		f = uploadFigure(outputs);
		CHECK(f.live);
		CHECK_EQ(f.kbps, 6160);
		CHECK_EQ(uploadFigure({}).kbps, 0);
	}

	// ---------------------------------------------------------------------
	// What Go live sends (the upload test's "needed")

	// OBS's stream encoder bitrate in Advanced mode: OBS saves only changed
	// values, so with nothing saved the encoder's own default applies (NVENC
	// 10000, x264 6000), not a made-up 2500.
	CHECK_EQ(streamEncoderBitrateKbps(0, 10000), 10000);
	CHECK_EQ(streamEncoderBitrateKbps(0, 6000), 6000);
	CHECK_EQ(streamEncoderBitrateKbps(8000, 10000), 8000);
	CHECK_EQ(streamEncoderBitrateKbps(-1, 0), 2500);
	CHECK_EQ(streamEncoderBitrateKbps(0, 0), 2500);

	int w = 0;
	int h = 0;
	CHECK(parseResolution("1920x1080", w, h) && w == 1920 && h == 1080);
	CHECK(parseResolution("2560x1440", w, h) && w == 2560 && h == 1440);
	CHECK(!parseResolution("", w, h));
	CHECK(!parseResolution("1920", w, h));
	CHECK(!parseResolution("x1080", w, h));
	CHECK(!parseResolution("1920x", w, h));
	CHECK(!parseResolution("1920 x 1080", w, h));
	CHECK(!parseResolution("0x1080", w, h));
	CHECK(!parseResolution("19200000x1080", w, h));
	CHECK(w == 2560 && h == 1440); // untouched on failure

	{
		// The report: Twitch is OBS's own stream at 1440p60, YouTube shares
		// OBS's encoder. NVENC with no bitrate saved in the profile was read
		// as 2500, so both streams came out at 2500 + 160 and the test said
		// "they need 5.3 Mbit/s together".
		GoLiveMain main;
		main.configured = true;
		main.platform = Platform::Twitch;
		main.video = video(streamEncoderBitrateKbps(0, 2500), 2560, 1440);
		const std::vector<GoLiveDestination> yt{
			destination("yt", Platform::YouTube, video(12000, 2560, 1440), EncoderMode::Share)};
		CHECK_EQ(goLiveTotalKbps(goLiveStreams(main, yt)), 5320);
		// With the encoder's real default both send 10000.
		main.video.bitrateKbps = streamEncoderBitrateKbps(0, 10000);
		const std::vector<GoLiveStream> streams = goLiveStreams(main, yt);
		CHECK_EQ(streams.size(), 2u);
		CHECK(streams[0].isMain && streams[0].id.empty() && streams[0].totalKbps() == 10160);
		CHECK(streams[1].sharesMainEncoder && streams[1].video.bitrateKbps == 10000);
		CHECK_EQ(goLiveTotalKbps(streams), 20320);
	}

	{
		// Twitch at 1080p60 (OBS rescales its stream), YouTube at 1440p60 with
		// its own encoder: each counts with its own bitrate and audio.
		GoLiveMain main;
		main.configured = true;
		main.platform = Platform::Twitch;
		main.video = video(6000, 1920, 1080);
		std::vector<GoLiveDestination> list{destination("yt", Platform::YouTube, video(12000, 2560, 1440))};
		std::vector<GoLiveStream> streams = goLiveStreams(main, list);
		CHECK_EQ(streams.size(), 2u);
		CHECK_EQ(streams[0].totalKbps(), 6160);
		CHECK(!streams[1].sharesMainEncoder);
		CHECK_EQ(streams[1].video.bitrateKbps, 12000);
		CHECK_EQ(streams[1].video.height, 1440);
		CHECK_EQ(streams[1].totalKbps(), 12160);
		CHECK_EQ(goLiveTotalKbps(streams), 18320);

		// Same settings as OBS's stream (Auto): shares the encoder, but it is
		// still a full stream of its own over the line: counted once each.
		list[0].wanted = video(6000, 1920, 1080);
		streams = goLiveStreams(main, list);
		CHECK(streams[1].sharesMainEncoder);
		CHECK_EQ(goLiveTotalKbps(streams), 12320);

		// OBS's audio is 128 and YouTube uses OBS's track: it shares OBS's
		// audio encoder, so it sends 128 too. On another track: its own 160.
		main.audioKbps = 128;
		streams = goLiveStreams(main, list);
		CHECK_EQ(streams[1].audioKbps, 128);
		list[0].audioTrack = 2;
		streams = goLiveStreams(main, list);
		CHECK_EQ(streams[1].audioKbps, 160);
		list[0].audioTrack = 1;
		main.audioKbps = 160;

		// Only what Go live starts: switched off, disabled or without a key
		// is not counted.
		list.push_back(destination("kick", Platform::Kick, video(6000, 1920, 1080)));
		CHECK_EQ(goLiveStreams(main, list).size(), 3u);
		list[1].startWithObs = false;
		CHECK_EQ(goLiveStreams(main, list).size(), 2u);
		list[1].startWithObs = true;
		list[1].enabled = false;
		CHECK_EQ(goLiveStreams(main, list).size(), 2u);
		list[1].enabled = true;
		list[1].hasKey = false;
		CHECK_EQ(goLiveStreams(main, list).size(), 2u);
		list.pop_back();

		// OBS's stream switched off for Go live (or not set up): it isn't
		// counted, and nothing can share its encoder, so YouTube sends its
		// own settings.
		list[0].mode = EncoderMode::Share;
		list[0].wanted = video(12000, 2560, 1440);
		main.withGoLive = false;
		streams = goLiveStreams(main, list);
		CHECK_EQ(streams.size(), 1u);
		CHECK(!streams[0].sharesMainEncoder && streams[0].video.bitrateKbps == 12000);
		CHECK_EQ(goLiveTotalKbps(streams), 12160);
		main.withGoLive = true;
		main.configured = false;
		CHECK_EQ(goLiveTotalKbps(goLiveStreams(main, list)), 12160);
		main.configured = true;

		// Another canvas (vertical) never shares
		list[0].onMainCanvas = false;
		list[0].wanted = video(6000, 1080, 1920, 30);
		streams = goLiveStreams(main, list);
		CHECK(!streams[1].sharesMainEncoder && streams[1].video.fps == 30);
		CHECK_EQ(goLiveTotalKbps(streams), 12320);
	}
	CHECK_EQ(goLiveTotalKbps({}), 0);

	TEST_MAIN_END();
}
