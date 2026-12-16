// SPDX-License-Identifier: GPL-2.0-or-later
#include "speed_test.hpp"

#include "config.hpp"
#include "output_manager.hpp"

#include "../secrets/credential_store.hpp"

#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <media-io/video-io.h>

#include <QDateTime>
#include <QMetaObject>

namespace blufox {

namespace {

constexpr int kSampleMs = 500;

const char *audioEncoderId()
{
	if (obs_get_encoder_codec("ffmpeg_aac"))
		return "ffmpeg_aac";
	if (obs_get_encoder_codec("CoreAudio_AAC"))
		return "CoreAudio_AAC";
	return "ffmpeg_aac";
}

bool anythingLive()
{
	return obs_frontend_streaming_active() || OutputManager::instance().anyActive();
}

} // namespace

SpeedTest &SpeedTest::instance()
{
	static SpeedTest *test = new SpeedTest();
	return *test;
}

SpeedTest::SpeedTest()
{
	timer_.setInterval(kSampleMs);
	connect(&timer_, &QTimer::timeout, this, &SpeedTest::sample);
	// A platform started from the dock (or OBS's own stream) ends the test at
	// once: it may use the same Twitch key.
	connect(&OutputManager::instance(), &OutputManager::changed, this, [this] {
		if (running_ && anythingLive())
			fail(QStringLiteral("SpeedTest.Error.Live"));
	});
}

SpeedTestPlan SpeedTest::plan(QString *destinationId) const
{
	SpeedTestPlan p;
	OutputManager &om = OutputManager::instance();
	if (!om.frontendReady())
		return p;
	p.anythingLive = anythingLive();
	const MainStreamInfo main = om.mainStream();
	if (main.platform == Platform::Twitch) {
		p.mainIsTwitch = true;
		if (obs_service_t *service = obs_frontend_get_streaming_service()) {
			const char *url = obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_SERVER_URL);
			p.mainServer = url ? url : "";
		}
	}
	for (const Destination &d : Config::instance().destinations) {
		if (d.platform != Platform::Twitch || !Config::instance().hasKey(d.id))
			continue;
		p.destinationIsTwitch = true;
		p.destinationServer = d.server.trimmed().toStdString();
		if (destinationId)
			*destinationId = d.id;
		break;
	}
	return p;
}

SpeedTestBlock SpeedTest::check(SpeedTestSource *source) const
{
	SpeedTestBlock block = SpeedTestBlock::None;
	const SpeedTestSource s = pickSpeedTestSource(plan(nullptr), block);
	if (source)
		*source = s;
	return block;
}

bool SpeedTest::start(int targetKbps)
{
	if (running_)
		return true;
	QString destinationId;
	const SpeedTestPlan p = plan(&destinationId);
	SpeedTestBlock block = SpeedTestBlock::None;
	const SpeedTestSource source = pickSpeedTestSource(p, block);
	if (source == SpeedTestSource::None)
		return false;
	running_ = true;
	targetKbps_ = targetKbps;
	samples_.clear();
	emit progress(kSpeedTestSeconds);
	if (source == SpeedTestSource::MainStream) {
		// OBS's own Twitch key, sent only to OBS's own Twitch server.
		obs_service_t *service = obs_frontend_get_streaming_service();
		const char *k = service ? obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_STREAM_KEY)
					: nullptr;
		std::string key = k ? k : "";
		begin(p.mainServer, key);
		secrets::wipe(key);
		return true;
	}
	// A Twitch platform added here: its key comes from the credential store.
	const std::string server = p.destinationServer;
	Config::instance().key(destinationId, this, [this, server](std::string key) {
		if (running_ && !output_)
			begin(server, key);
		secrets::wipe(key);
	});
	return true;
}

void SpeedTest::begin(const std::string &server, std::string &key)
{
	// Checked again: the key arrives a moment later, and something may have
	// started meanwhile. The same key would end a running stream.
	if (anythingLive()) {
		fail(QStringLiteral("SpeedTest.Error.Live"));
		return;
	}
	if (!isTwitchIngest(server)) {
		fail(QStringLiteral("SpeedTest.Error.NotTwitch"));
		return;
	}
	std::string testKey = bandwidthTestKey(key);
	secrets::wipe(key);
	if (testKey.empty()) {
		fail(QStringLiteral("SpeedTest.Error.NoKey"));
		return;
	}

	obs_data_t *serviceSettings = obs_data_create();
	obs_data_set_string(serviceSettings, "server", server.c_str());
	obs_data_set_string(serviceSettings, "key", testKey.c_str());
	obs_data_set_bool(serviceSettings, "use_auth", false);
	secrets::wipe(testKey);
	service_ = obs_service_create_private("rtmp_custom", "BluFox Live upload test", serviceSettings);
	obs_data_release(serviceSettings);
	output_ = obs_output_create("rtmp_output", "BluFox Live upload test", nullptr, nullptr);
	if (!service_ || !output_) {
		fail(QStringLiteral("SpeedTest.Error.Generic"));
		return;
	}
	obs_output_set_service(output_, service_);
	obs_output_set_reconnect_settings(output_, 0, 0); // a test never reconnects

	// The test can only show what it sends, so the encoder must really send
	// the target, also for a still or black scene that would otherwise
	// compress to almost nothing. x264 in CBR does: OBS turns on x264's
	// filler data for CBR, and the options below ask for it again (HRD in CBR
	// mode pads to the bitrate as well, also on x264 builds without the
	// filler option). Always x264, never OBS's stream encoder, at 720p and a
	// fast preset so the test costs little CPU.
	obs_data_t *vs = obs_data_create();
	obs_data_set_string(vs, "rate_control", "CBR");
	obs_data_set_int(vs, "bitrate", targetKbps_);
	obs_data_set_bool(vs, "use_bufsize", false); // VBV buffer = bitrate: an even stream
	obs_data_set_int(vs, "keyint_sec", 2);
	obs_data_set_string(vs, "preset", "veryfast");
	obs_data_set_string(vs, "x264opts", "nal-hrd=cbr filler=1");
	video_ = obs_video_encoder_create("obs_x264", "BluFox Live upload test video", vs, nullptr);
	obs_data_release(vs);
	obs_data_t *as = obs_data_create();
	obs_data_set_int(as, "bitrate", 160);
	audio_ = obs_audio_encoder_create(audioEncoderId(), "BluFox Live upload test audio", as, 0, nullptr);
	obs_data_release(as);
	if (!video_ || !audio_) {
		fail(QStringLiteral("SpeedTest.Error.Generic"));
		return;
	}
	video_t *video = obs_get_video();
	obs_encoder_set_video(video_, video);
	if (const struct video_output_info *voi = video_output_get_info(video)) {
		if (voi->height > 720 && voi->width > 0) {
			const uint32_t width = (voi->width * 720u / voi->height) & ~1u;
			obs_encoder_set_scaled_size(video_, width, 720);
		}
	}
	obs_encoder_set_audio(audio_, obs_get_audio());
	obs_output_set_video_encoder(output_, video_);
	obs_output_set_audio_encoder(output_, audio_, 0);

	signal_handler_connect(obs_output_get_signal_handler(output_), "stop", onStop, this);
	startMs_ = QDateTime::currentMSecsSinceEpoch();
	if (!obs_output_start(output_)) {
		fail(QStringLiteral("SpeedTest.Error.Connect"));
		return;
	}
	obs_log(LOG_INFO, "upload test started (%d kbps)", targetKbps_);
	timer_.start();
}

void SpeedTest::onStop(void *data, calldata_t *cd)
{
	auto *self = static_cast<SpeedTest *>(data);
	const long long code = calldata_int(cd, "code");
	// libobs calls this on its own thread.
	QMetaObject::invokeMethod(
		self,
		[self, code] {
			if (!self->running_)
				return;
			if (code == OBS_OUTPUT_INVALID_STREAM)
				self->fail(QStringLiteral("SpeedTest.Error.Key"));
			else
				self->fail(QStringLiteral("SpeedTest.Error.Connect"));
		},
		Qt::QueuedConnection);
}

void SpeedTest::sample()
{
	if (!running_ || !output_)
		return;
	if (anythingLive()) {
		fail(QStringLiteral("SpeedTest.Error.Live"));
		return;
	}
	const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - startMs_;
	SpeedSample s;
	s.ms = elapsed;
	s.bytes = obs_output_get_total_bytes(output_);
	s.droppedFrames = obs_output_get_frames_dropped(output_);
	s.totalFrames = obs_output_get_total_frames(output_);
	s.congestion = static_cast<double>(obs_output_get_congestion(output_));
	samples_.push_back(s);
	const int left = kSpeedTestSeconds - static_cast<int>(elapsed / 1000);
	emit progress(left > 0 ? left : 0);
	if (elapsed < kSpeedTestSeconds * 1000LL)
		return;
	const SpeedResult result = evaluateSpeedTest(samples_);
	teardown();
	obs_log(LOG_INFO, "upload test finished (%d kbps sent, %d kbps carried, %s)", targetKbps_, result.measuredKbps,
		result.verdict == SpeedVerdict::AtLeast   ? "clean"
		: result.verdict == SpeedVerdict::Limited ? "limited"
							  : "failed");
	if (result.verdict == SpeedVerdict::Failed)
		emit failed(QStringLiteral("SpeedTest.Error.Connect"));
	else
		emit finished(result);
}

void SpeedTest::cancel()
{
	if (running_)
		fail(QStringLiteral("SpeedTest.Cancelled"));
}

void SpeedTest::fail(const QString &textKey)
{
	teardown();
	emit failed(textKey);
}

void SpeedTest::teardown()
{
	running_ = false;
	timer_.stop();
	if (output_) {
		signal_handler_disconnect(obs_output_get_signal_handler(output_), "stop", onStop, this);
		if (obs_output_active(output_))
			obs_output_force_stop(output_);
		obs_output_release(output_);
		output_ = nullptr;
	}
	if (service_) {
		obs_service_release(service_);
		service_ = nullptr;
	}
	if (video_) {
		obs_encoder_release(video_);
		video_ = nullptr;
	}
	if (audio_) {
		obs_encoder_release(audio_);
		audio_ = nullptr;
	}
	samples_.clear();
}

} // namespace blufox
