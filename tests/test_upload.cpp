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

	TEST_MAIN_END();
}
