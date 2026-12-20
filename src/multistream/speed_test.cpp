// SPDX-License-Identifier: GPL-2.0-or-later
#include "speed_test.hpp"

#include "config.hpp"
#include "output_manager.hpp"

#include "../net/blufox_api.hpp"
#include "../secrets/credential_store.hpp"

#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <media-io/video-io.h>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QMetaObject>

#include <algorithm>
#include <cstddef>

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

// A test id as BluFox's server makes them (22 URL-safe characters).
bool validTestId(const QString &id)
{
	static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_-]{22}$"));
	return shape.match(id).hasMatch();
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
			fail(liveKey());
	});
}

SpeedTestPlan SpeedTest::plan(QString *destinationId) const
{
	SpeedTestPlan p;
	OutputManager &om = OutputManager::instance();
	if (!om.frontendReady())
		return p;
	p.anythingLive = anythingLive();
	p.blufoxSignedIn = BluFoxApi::instance().isSignedIn();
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

bool SpeedTest::start(int plannedTotalKbps)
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
	finishing_ = false;
	source_ = source;
	ladder_ = speedTestLadder(plannedTotalKbps);
	step_ = 0;
	doneSamples_ = 0;
	samples_.clear();
	emit progress(0, ladder_.front());
	if (source != SpeedTestSource::BluFox) {
		startTwitch(source, p, destinationId);
		return true;
	}
	// BluFox's server: ask for a test first. When it can't be had (not
	// answering, not allowed, limit reached), Twitch's test instead, if
	// there is one. Nothing has been sent yet then, so never both at once.
	BluFoxApi::instance().speedtestPost("start", this, [this](int status, const QByteArray &body) {
		if (!running_ || source_ != SpeedTestSource::BluFox || probe_) {
			// Cancelled meanwhile: end the server's test at once, so the next
			// one isn't refused while this one would still count as running.
			const QString id =
				QJsonDocument::fromJson(body).object().value(QStringLiteral("testId")).toString();
			if (status == 200 && validTestId(id))
				BluFoxApi::instance().speedtestPost(id.toStdString() + "/finish", this,
								    [](int, const QByteArray &) {});
			return;
		}
		if (status == 200)
			beginServer(body);
		else
			fallBackToTwitch();
	});
	return true;
}

void SpeedTest::startTwitch(SpeedTestSource source, const SpeedTestPlan &p, const QString &destinationId)
{
	source_ = source;
	if (source == SpeedTestSource::MainStream) {
		// OBS's own Twitch key, sent only to OBS's own Twitch server.
		obs_service_t *service = obs_frontend_get_streaming_service();
		const char *k = service ? obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_STREAM_KEY)
					: nullptr;
		std::string key = k ? k : "";
		begin(p.mainServer, key);
		secrets::wipe(key);
		return;
	}
	// A Twitch platform added here: its key comes from the credential store.
	const std::string server = p.destinationServer;
	Config::instance().key(destinationId, this, [this, server](std::string key) {
		if (running_ && !output_)
			begin(server, key);
		secrets::wipe(key);
	});
}

void SpeedTest::fallBackToTwitch()
{
	QString destinationId;
	const SpeedTestPlan p = plan(&destinationId);
	SpeedTestBlock block = SpeedTestBlock::None;
	const SpeedTestSource source = pickTwitchSpeedTestSource(p, block);
	if (source == SpeedTestSource::None) {
		fail(block == SpeedTestBlock::Live ? liveKey() : QStringLiteral("SpeedTest.Error.Server"));
		return;
	}
	obs_log(LOG_INFO, "upload test: BluFox's server isn't available, using Twitch's bandwidth test");
	startTwitch(source, p, destinationId);
}

QString SpeedTest::liveKey() const
{
	return source_ == SpeedTestSource::BluFox ? QStringLiteral("SpeedTest.Error.LiveServer")
						  : QStringLiteral("SpeedTest.Error.Live");
}

void SpeedTest::beginServer(const QByteArray &startBody)
{
	if (anythingLive()) {
		fail(liveKey());
		return;
	}
	const QJsonObject o = QJsonDocument::fromJson(startBody).object();
	const QString id = o.value(QStringLiteral("testId")).toString();
	if (!validTestId(id)) {
		fallBackToTwitch();
		return;
	}
	testId_ = id.toStdString();
	const long long maxChunk = static_cast<long long>(o.value(QStringLiteral("chunkBytes")).toDouble(0));
	BluFoxApi &api = BluFoxApi::instance();
	probe_ = std::make_unique<UploadProbe>(api.speedtestChunkUrl(testId_), api.speedtestToken(), maxChunk);
	startMs_ = QDateTime::currentMSecsSinceEpoch();
	if (!probe_->start(ladder_[step_])) {
		fail(QStringLiteral("SpeedTest.Error.Server"));
		return;
	}
	obs_log(LOG_INFO, "upload test started with BluFox's server (%d kbps, up to %d kbps)", ladder_.front(),
		ladder_.back());
	timer_.start();
}

void SpeedTest::begin(const std::string &server, std::string &key)
{
	// Checked again: the key arrives a moment later, and something may have
	// started meanwhile. The same key would end a running stream.
	if (anythingLive()) {
		fail(liveKey());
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
	// each step's rate, also for a still or black scene that would otherwise
	// compress to almost nothing. x264 in CBR does: OBS turns on x264's
	// filler data for CBR, and the options below ask for it again (HRD in CBR
	// mode pads to the bitrate as well, also on x264 builds without the
	// filler option). Always x264, never OBS's stream encoder, at 720p and a
	// fast preset so the test costs little CPU.
	obs_data_t *vs = obs_data_create();
	obs_data_set_string(vs, "rate_control", "CBR");
	obs_data_set_int(vs, "bitrate", ladder_[step_]);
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
	obs_log(LOG_INFO, "upload test started (%d kbps, up to %d kbps)", ladder_.front(), ladder_.back());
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
			if (code == OBS_OUTPUT_INVALID_STREAM) {
				self->fail(QStringLiteral("SpeedTest.Error.Key"));
				return;
			}
			// Steps already done were clean: what they carried still holds
			// (as a lower bound) when the connection ends at a higher rate.
			const std::vector<SpeedSample> done(self->samples_.begin(),
							    self->samples_.begin() +
								    static_cast<std::ptrdiff_t>(self->doneSamples_));
			if (evaluateSpeedTest(done).verdict != SpeedVerdict::Failed) {
				obs_log(LOG_INFO, "upload test: the connection ended at %d kbps",
					self->ladder_[self->step_]);
				self->finish(done);
				return;
			}
			self->fail(QStringLiteral("SpeedTest.Error.Connect"));
		},
		Qt::QueuedConnection);
}

void SpeedTest::sample()
{
	if (!running_ || finishing_ || (!output_ && !probe_))
		return;
	if (anythingLive()) {
		fail(liveKey());
		return;
	}
	const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - startMs_;
	SpeedSample s;
	s.ms = elapsed;
	if (probe_) {
		const UploadProbe::Stats st = probe_->stats();
		if (st.failed) {
			// The server ended it (over, limit) or the connection failed:
			// the steps already done still count, as a lower bound.
			obs_log(LOG_INFO, "upload test: BluFox's server stopped taking data (%d) at %d kbps",
				st.failStatus, ladder_[step_]);
			const std::vector<SpeedSample> done(
				samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(doneSamples_));
			finish(done);
			return;
		}
		s.bytes = st.sentBytes;
		s.droppedFrames = st.droppedFrames;
		s.totalFrames = st.totalFrames;
		s.congestion = st.congestion;
	} else {
		s.bytes = obs_output_get_total_bytes(output_);
		s.droppedFrames = obs_output_get_frames_dropped(output_);
		s.totalFrames = obs_output_get_total_frames(output_);
		s.congestion = static_cast<double>(obs_output_get_congestion(output_));
	}
	s.targetKbps = ladder_[step_];
	samples_.push_back(s);
	const long long longest = speedTestDurationMs(ladder_.size());
	emit progress(static_cast<int>(std::min<long long>(1000, elapsed * 1000 / std::max(1LL, longest))),
		      ladder_[step_]);
	if (elapsed < speedTestStepEndMs(step_))
		return;
	// The step is done: up to the next rate while the line keeps up.
	const std::vector<SpeedStep> steps = speedTestSteps(samples_);
	if (step_ + 1 < ladder_.size() && !steps.empty() && speedTestShouldStepUp(steps.back())) {
		doneSamples_ = samples_.size();
		++step_;
		setBitrate(ladder_[step_]);
		return;
	}
	finish(samples_);
}

void SpeedTest::setBitrate(int kbps)
{
	if (probe_) {
		probe_->setStep(kbps, static_cast<int>(step_));
		return;
	}
	// The same as OBS's own dynamic bitrate: x264 takes a new rate while it runs.
	obs_data_t *vs = obs_encoder_get_settings(video_);
	obs_data_set_int(vs, "bitrate", kbps);
	obs_encoder_update(video_, vs);
	obs_data_release(vs);
}

void SpeedTest::finish(const std::vector<SpeedSample> &samples)
{
	const int top = ladder_.empty() ? 0 : ladder_[step_];
	auto report = [this, top](const SpeedResult &result, bool serverTimed) {
		teardown();
		obs_log(LOG_INFO, "upload test finished (%s, up to %d kbps sent, %d kbps carried, %s)",
			source_ == SpeedTestSource::BluFox ? (serverTimed ? "BluFox, server-timed" : "BluFox")
							   : "Twitch",
			top, result.measuredKbps,
			result.verdict == SpeedVerdict::AtLeast
				? (result.reachedCeiling ? "clean to the ceiling" : "clean")
			: result.verdict == SpeedVerdict::Limited ? "limited"
								  : "failed");
		if (result.verdict == SpeedVerdict::Failed)
			emit failed(source_ == SpeedTestSource::BluFox ? QStringLiteral("SpeedTest.Error.Server")
								       : QStringLiteral("SpeedTest.Error.Connect"));
		else
			emit finished(result);
	};
	if (!probe_) {
		report(evaluateSpeedTest(samples), false);
		return;
	}
	// BluFox's server: stop sending, then its timings decide what arrived.
	finishing_ = true;
	timer_.stop();
	probe_->stop();
	std::vector<SpeedStep> steps = speedTestSteps(samples);
	BluFoxApi::instance().speedtestPost(
		testId_ + "/finish", this, [this, steps, report](int status, const QByteArray &body) mutable {
			if (!running_ || !finishing_)
				return;
			std::vector<ServerStep> server;
			if (status == 200) {
				testId_.clear(); // ended on the server
				const QJsonArray list =
					QJsonDocument::fromJson(body).object().value(QStringLiteral("steps")).toArray();
				for (const QJsonValue &v : list) {
					const QJsonObject o = v.toObject();
					ServerStep st;
					st.step = o.value(QStringLiteral("step")).toInt(-1);
					st.kbps = o.value(QStringLiteral("kbps")).toInt(0);
					server.push_back(st);
				}
				applyServerTimings(steps, server);
			}
			report(evaluateSpeedSteps(steps), status == 200);
		});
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
	finishing_ = false;
	timer_.stop();
	if (probe_) {
		probe_->stop();
		probe_.reset();
	}
	if (!testId_.empty()) {
		// Ends a test the server still counts as running (cancelled, failed).
		// Harmless after a finish: the server answers 404 then.
		const std::string id = testId_;
		testId_.clear();
		BluFoxApi::instance().speedtestPost(id + "/finish", this, [](int, const QByteArray &) {});
	}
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
