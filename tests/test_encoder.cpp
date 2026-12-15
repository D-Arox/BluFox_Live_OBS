// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "quality.hpp"

using namespace blufox;

static VideoSettings v(const char *codec, int kbps, int w, int h, int fps)
{
	VideoSettings s;
	s.codec = codec;
	s.bitrateKbps = kbps;
	s.width = w;
	s.height = h;
	s.fps = fps;
	return s;
}

int main()
{
	MainEncoderInfo main;
	main.available = true;
	main.video = v("h264", 6000, 1920, 1080, 60);

	// Auto + same settings: share (the YouTube row of the design)
	{
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Auto, v("h264", 6000, 1920, 1080, 60), main);
		CHECK(d.choice == EncoderChoice::ShareMain);
		CHECK(d.reason == EncoderReason::SettingsMatch);
		CHECK_EQ(d.effective.bitrateKbps, 6000);
	}
	// Auto + different settings: own encoder (the Kick row of the design)
	{
		auto d = decideEncoder(Platform::Kick, EncoderMode::Auto, v("h264", 4500, 1664, 936, 60), main);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::SettingsDiffer);
		CHECK_EQ(d.effective.height, 936);
		CHECK_EQ(d.effective.bitrateKbps, 4500);
	}
	// Own is respected even when the settings match
	{
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Own, main.video, main);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::UserChoseOwn);
	}
	// Share is respected when the platform accepts the main stream
	{
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Share, v("h264", 3000, 1280, 720, 60), main);
		CHECK(d.choice == EncoderChoice::ShareMain);
		CHECK(d.reason == EncoderReason::UserChoseShare);
		CHECK_EQ(d.effective.height, 1080);
	}
	// Nothing to share while the main stream is off
	{
		MainEncoderInfo off;
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Share, main.video, off);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::MainNotAvailable);
	}
	// Kick takes H.264 only
	{
		MainEncoderInfo hevc = main;
		hevc.video.codec = "hevc";
		auto d = decideEncoder(Platform::Kick, EncoderMode::Share, v("hevc", 6000, 1920, 1080, 60), hevc);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::CodecNotAccepted);
		CHECK_EQ(d.effective.codec, std::string("h264"));
		// ...but YouTube takes HEVC
		auto y = decideEncoder(Platform::YouTube, EncoderMode::Auto, v("hevc", 6000, 1920, 1080, 60), hevc);
		CHECK(y.choice == EncoderChoice::ShareMain);
	}
	// Main above the platform's limit: own encoder, clamped
	{
		MainEncoderInfo big = main;
		big.video.bitrateKbps = 12000;
		auto d = decideEncoder(Platform::Kick, EncoderMode::Share, v("h264", 12000, 1920, 1080, 60), big);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::MainAbovePlatformLimit);
		CHECK_EQ(d.effective.bitrateKbps, 8000);

		MainEncoderInfo uhd = main;
		uhd.video = v("h264", 8000, 3840, 2160, 60);
		auto k = decideEncoder(Platform::Kick, EncoderMode::Own, v("h264", 8000, 3840, 2160, 60), uhd);
		CHECK_EQ(k.effective.height, 1080);
		CHECK_EQ(k.effective.width, 1920);
	}
	// The frame rate always follows the main canvas
	{
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Own, v("h264", 3000, 1280, 720, 30), main);
		CHECK_EQ(d.effective.fps, 60);
	}
	// settingsCanShare for the wizard suggestion
	CHECK(settingsCanShare(Platform::YouTube, main.video, main.video));
	CHECK(!settingsCanShare(Platform::YouTube, v("h264", 4500, 1920, 1080, 60), main.video));

	// Another canvas (e.g. a vertical one) never shares the main encoder
	{
		auto d = decideEncoder(Platform::YouTube, EncoderMode::Share, v("h264", 4000, 1080, 1920, 30), main,
				       false);
		CHECK(d.choice == EncoderChoice::OwnEncoder);
		CHECK(d.reason == EncoderReason::OtherCanvas);
		CHECK_EQ(d.effective.fps, 30);
		CHECK_EQ(d.effective.height, 1920 > 2160 ? 2160 : 1920);
	}

	// Extra encoder load before going live
	{
		EncoderLoadInput yt{"YouTube", true, false, main.video};
		EncoderLoadInput kick{"Kick", false, true, v("h264", 4500, 1664, 936, 60)};
		EncoderLoadInput vert{"Vertical", false, false, v("h264", 3000, 720, 1280, 30)};
		auto loads = estimateExtraEncoderLoad(main.video, {yt, kick, vert});
		CHECK_EQ(loads.size(), size_t(2)); // the shared one costs nothing
		CHECK(loads.size() == 2 && loads[0].name == "Kick" && loads[0].hardware);
		CHECK(loads.size() == 2 && loads[0].percentOfMain == 75);
		CHECK(loads.size() == 2 && loads[1].percentOfMain == 22);
	}
	CHECK(isHardwareEncoderId("jim_nvenc"));
	CHECK(isHardwareEncoderId("obs_nvenc_h264_tex"));
	CHECK(isHardwareEncoderId("h264_texture_amf"));
	CHECK(isHardwareEncoderId("obs_qsv11_v2"));
	CHECK(isHardwareEncoderId("com.apple.videotoolbox.videoencoder.ave.avc"));
	CHECK(isHardwareEncoderId("ffmpeg_vaapi_tex"));
	CHECK(!isHardwareEncoderId("obs_x264"));
	CHECK(!isHardwareEncoderId("ffmpeg_svt_av1"));

	TEST_MAIN_END();
}
