// SPDX-License-Identifier: GPL-2.0-or-later
#include "output_manager.hpp"

#include "../core/presets.hpp"
#include "../core/url.hpp"
#include "canvas.hpp"
#include "../secrets/credential_store.hpp"
#include "../ui/i18n.hpp"

#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <util/platform.h>
#include <media-io/video-io.h>

#include <QDateTime>
#include <QDir>

#include <cstring>

namespace blufox {

struct OutputManager::Runtime {
	QString id;
	obs_output_t *output = nullptr;
	obs_service_t *service = nullptr;
	obs_encoder_t *ownVideo = nullptr;
	obs_encoder_t *ownAudio = nullptr;
	SignalContext *ctx = nullptr;
	OutputState state = OutputState::Off;
	ReconnectTracker reconnects;
	qint64 liveSinceMs = 0;
	QString lastError;
	EncoderDecision decision;
	bool startedWithObs = false;
	bool restartPending = false;
	bool keyPending = false;
	CanvasRef canvas;
	QString canvasName;
	FrameCounters prev, cur;
	qint64 windowAtMs = 0;
	DropDiagnosis drops;
	bool hardware = false;
};

namespace {

qint64 nowMs()
{
	return QDateTime::currentMSecsSinceEpoch();
}

std::string codecFromEncoderId(const char *id)
{
	if (!id)
		return "h264";
	if (const char *codec = obs_get_encoder_codec(id))
		return codec;
	const QString s = QString::fromUtf8(id).toLower();
	if (s.contains("hevc") || s.contains("h265"))
		return "hevc";
	if (s.contains("av1"))
		return "av1";
	return "h264";
}

// OBS's stream encoder bitrate in Advanced output mode. OBS saves only the
// values that were changed in streamEncoder.json, so a bitrate never touched
// is the encoder's own default (x264 6000, NVENC 10000), not 2500.
int readAdvancedBitrate(const char *encoderId)
{
	int encoderDefault = 0;
	if (encoderId && *encoderId) {
		if (obs_data_t *defaults = obs_encoder_defaults(encoderId)) {
			encoderDefault = static_cast<int>(obs_data_get_int(defaults, "bitrate"));
			obs_data_release(defaults);
		}
	}
	int saved = 0;
	if (char *profile = obs_frontend_get_current_profile_path()) {
		const QString file = QDir(QString::fromUtf8(profile)).filePath(QStringLiteral("streamEncoder.json"));
		bfree(profile);
		if (obs_data_t *data = obs_data_create_from_json_file_safe(file.toUtf8().constData(), "bak")) {
			if (obs_data_has_user_value(data, "bitrate"))
				saved = static_cast<int>(obs_data_get_int(data, "bitrate"));
			obs_data_release(data);
		}
	}
	return streamEncoderBitrateKbps(saved, encoderDefault);
}

const char *audioEncoderId()
{
	if (obs_get_encoder_codec("ffmpeg_aac"))
		return "ffmpeg_aac";
	if (obs_get_encoder_codec("CoreAudio_AAC"))
		return "CoreAudio_AAC";
	return "ffmpeg_aac";
}

QString stopMessage(long long code, obs_output_t *output)
{
	const char *last = output ? obs_output_get_last_error(output) : nullptr;
	if (last && *last)
		return QString::fromUtf8(last).left(200);
	switch (code) {
	case OBS_OUTPUT_BAD_PATH:
		return T("Error.BadServer");
	case OBS_OUTPUT_CONNECT_FAILED:
		return T("Error.ConnectFailed");
	case OBS_OUTPUT_INVALID_STREAM:
		return T("Error.InvalidKey");
	case OBS_OUTPUT_DISCONNECTED:
		return T("Error.Disconnected");
	default:
		return T("Error.Generic");
	}
}

} // namespace

OutputManager &OutputManager::instance()
{
	static OutputManager *manager = new OutputManager();
	return *manager;
}

OutputManager::OutputManager()
{
	statsTimer_.setInterval(1000);
	connect(&statsTimer_, &QTimer::timeout, this, [this] {
		updateStats();
		emit changed();
	});
}

void OutputManager::setFrontendReady(bool ready)
{
	frontendReady_ = ready;
	mainCacheAtMs_ = 0;
	if (ready)
		statsTimer_.start();
	else
		statsTimer_.stop();
	emit changed();
}

OutputManager::~OutputManager() = default;

MainStreamInfo OutputManager::mainStream() const
{
	// The dock asks often; reading the profile once per half second is plenty.
	const qint64 now = nowMs();
	if (mainCacheAtMs_ == 0 || now - mainCacheAtMs_ > 500 || now < mainCacheAtMs_) {
		mainCache_ = computeMainStream();
		mainCacheAtMs_ = now;
	}
	return mainCache_;
}

MainStreamInfo OutputManager::computeMainStream() const
{
	MainStreamInfo info;
	if (!frontendReady_)
		return info;
	info.active = obs_frontend_streaming_active();

	obs_video_info ovi = {};
	const bool haveVideo = obs_get_video_info(&ovi);
	const int fps = haveVideo && ovi.fps_den ? static_cast<int>(ovi.fps_num / ovi.fps_den) : 60;

	if (obs_service_t *service = obs_frontend_get_streaming_service()) {
		// The same check OBS's Start Streaming button makes before it shows
		// "Missing Stream Setup" (a server and, where needed, a key).
		info.streamConfigured = obs_service_can_try_to_connect(service);
		const char *type = obs_service_get_type(service);
		const char *url = obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_SERVER_URL);
		const std::string server = url ? url : "";
		// Only a listed service ("rtmp_common") has a service name. A Custom
		// service can keep the name of the service picked before, so it is
		// judged by its server alone.
		if (type && std::strcmp(type, "rtmp_common") == 0) {
			obs_data_t *settings = obs_service_get_settings(service);
			info.serviceName = QString::fromUtf8(obs_data_get_string(settings, "service"));
			obs_data_release(settings);
		}
		info.platform = detectPlatform(info.serviceName.toStdString(), server);
	}

	// What the profile is configured to send (also when not streaming).
	VideoSettings configured;
	configured.width = haveVideo ? static_cast<int>(ovi.output_width) : 1920;
	configured.height = haveVideo ? static_cast<int>(ovi.output_height) : 1080;
	configured.fps = fps;
	if (config_t *profile = obs_frontend_get_profile_config()) {
		const char *mode = config_get_string(profile, "Output", "Mode");
		if (mode && QString::fromUtf8(mode).compare("Advanced", Qt::CaseInsensitive) == 0) {
			const char *encoderId = config_get_string(profile, "AdvOut", "Encoder");
			configured.codec = codecFromEncoderId(encoderId);
			info.hardwareEncoder = isHardwareEncoderId(encoderId ? encoderId : "");
			configured.bitrateKbps = readAdvancedBitrate(encoderId);
			// "Rescale Output" in Settings -> Output -> Streaming: the stream
			// is sent at that size, not at OBS's output size.
			int rw = 0;
			int rh = 0;
			const char *rescale = config_get_string(profile, "AdvOut", "RescaleRes");
			if (config_get_bool(profile, "AdvOut", "Rescale") && rescale &&
			    parseResolution(rescale, rw, rh) && rh < configured.height) {
				configured.width = rw;
				configured.height = rh;
			}
			const int track = static_cast<int>(config_get_int(profile, "AdvOut", "TrackIndex"));
			info.audioTrack = track >= 1 && track <= 6 ? track : 1;
			const QString key = QStringLiteral("Track%1Bitrate").arg(track > 0 ? track : 1);
			const int abr = static_cast<int>(config_get_int(profile, "AdvOut", key.toUtf8().constData()));
			if (abr > 0)
				info.audioKbps = abr;
		} else {
			const char *enc = config_get_string(profile, "SimpleOutput", "StreamEncoder");
			const QString e = QString::fromUtf8(enc ? enc : "").toLower();
			configured.codec = e.contains("hevc") ? "hevc" : (e.contains("av1") ? "av1" : "h264");
			info.hardwareEncoder = !e.isEmpty() && e != QLatin1String("x264") && !e.contains("svt") &&
					       !e.contains("aom");
			const int vb = static_cast<int>(config_get_int(profile, "SimpleOutput", "VBitrate"));
			configured.bitrateKbps = vb > 0 ? vb : 2500;
			const int ab = static_cast<int>(config_get_int(profile, "SimpleOutput", "ABitrate"));
			if (ab > 0)
				info.audioKbps = ab;
		}
		info.enhancedBroadcasting = config_get_bool(profile, "Stream1", "EnableMultitrackVideo");
		info.probed = true;
	}
	info.configured = configured;
	info.encoder.video = configured;

	// While streaming, ask the real encoder.
	if (info.active) {
		if (obs_output_t *main = obs_frontend_get_streaming_output()) {
			if (obs_encoder_t *venc = obs_output_get_video_encoder(main)) {
				obs_data_t *s = obs_encoder_get_settings(venc);
				VideoSettings live;
				live.codec = obs_encoder_get_codec(venc) ? obs_encoder_get_codec(venc) : "h264";
				live.bitrateKbps = static_cast<int>(obs_data_get_int(s, "bitrate"));
				if (live.bitrateKbps <= 0)
					live.bitrateKbps = configured.bitrateKbps;
				live.width = static_cast<int>(obs_encoder_get_width(venc));
				live.height = static_cast<int>(obs_encoder_get_height(venc));
				live.fps = fps;
				info.hardwareEncoder = isHardwareEncoderId(obs_encoder_get_id(venc));
				obs_data_release(s);
				info.encoder.available = true;
				info.encoder.video = live;
			}
			obs_output_release(main);
		}
	}
	return info;
}

void OutputManager::baseSize(const Destination &d, int *width, int *height) const
{
	obs_video_info ovi = {};
	const bool haveVideo = obs_get_video_info(&ovi);
	*width = haveVideo ? static_cast<int>(ovi.output_width) : 1920;
	*height = haveVideo ? static_cast<int>(ovi.output_height) : 1080;
	CanvasInfo canvas;
	if (!d.canvasUuid.isEmpty() && findCanvas(d.canvasUuid, &canvas) && canvas.height > 0) {
		*width = canvas.width;
		*height = canvas.height;
	}
}

QString OutputManager::outputName(const QString &id) const
{
	if (id.isEmpty())
		return T("Main.Name");
	const Destination *d = Config::instance().find(id);
	return d ? d->displayName() : QString();
}

VideoSettings OutputManager::wantedSettings(const Destination &d) const
{
	obs_video_info ovi = {};
	const bool haveVideo = obs_get_video_info(&ovi);
	int fps = haveVideo && ovi.fps_den ? static_cast<int>(ovi.fps_num / ovi.fps_den) : 60;
	int baseW = 0;
	int baseH = 0;
	baseSize(d, &baseW, &baseH);
	CanvasInfo canvas;
	if (!d.canvasUuid.isEmpty() && findCanvas(d.canvasUuid, &canvas) && canvas.height > 0)
		fps = canvas.fps > 0 ? canvas.fps : fps;
	VideoSettings v;
	v.codec = codecFromEncoderId(d.encoderId.toUtf8().constData());
	v.bitrateKbps = d.bitrateKbps;
	v.height = d.height > 0 && d.height < baseH ? d.height : baseH;
	v.width = baseH > 0 ? baseW * v.height / baseH : baseW;
	v.width -= v.width % 2;
	v.fps = fps;
	return v;
}

EncoderDecision OutputManager::previewDecision(const Destination &d) const
{
	return previewDecision(d, mainStream());
}

EncoderDecision OutputManager::previewDecision(const Destination &d, const MainStreamInfo &main) const
{
	MainEncoderInfo preview = main.encoder;
	// Before going live, decide as if the main stream ran with its profile
	// settings, but only if OBS could start it: with Settings -> Stream not
	// set up there is no main encoder to share.
	if (!preview.available && main.probed && main.streamConfigured) {
		preview.available = true;
		preview.video = main.configured;
	}
	return decideEncoder(d.platform, d.encoderMode, wantedSettings(d), preview, d.canvasUuid.isEmpty());
}

bool OutputManager::isActive(const QString &id) const
{
	auto it = runtimes_.find(id);
	return it != runtimes_.end() && it->second->output && obs_output_active(it->second->output);
}

bool OutputManager::anyActive() const
{
	for (const auto &entry : runtimes_)
		if (entry.second->state != OutputState::Off && entry.second->state != OutputState::Error)
			return true;
	return false;
}

bool OutputManager::start(const QString &id, bool withObs)
{
	Destination *d = Config::instance().find(id);
	if (!d)
		return false;
	auto &slot = runtimes_[id];
	if (!slot) {
		slot = std::make_unique<Runtime>();
		slot->id = id;
	}
	Runtime &rt = *slot;
	if ((rt.output && obs_output_active(rt.output)) || rt.keyPending)
		return true;

	const PlatformInfo &info = platformInfo(d->platform);
	const IngestUrlStatus serverStatus = validateIngestUrl(d->server.toStdString(), info.requiresSecure);
	if (serverStatus != IngestUrlStatus::Ok && serverStatus != IngestUrlStatus::OkInsecure) {
		rt.state = OutputState::Error;
		rt.lastError = T("Error.BadServer");
		emit outputFailed(id, rt.lastError);
		emit changed();
		return false;
	}

	// The key comes from the credential store on its worker thread; the
	// output starts when it arrives. The UI shows "Starting" meanwhile.
	rt.keyPending = true;
	rt.state = OutputState::Starting;
	rt.lastError.clear();
	emit changed();
	Config::instance().key(id, this, [this, id, withObs](std::string key) {
		startWithKey(id, withObs, key);
		secrets::wipe(key);
	});
	return true;
}

void OutputManager::startWithKey(const QString &id, bool withObs, std::string &key)
{
	Destination *d = Config::instance().find(id);
	auto it = runtimes_.find(id);
	if (!d || it == runtimes_.end())
		return;
	Runtime &rt = *it->second;
	rt.keyPending = false;
	if (rt.state != OutputState::Starting || !frontendReady_)
		return; // stopped or shutting down meanwhile

	const KeyCheck keyCheck = checkStreamKey(d->platform, key);
	if (isBlocking(keyCheck)) {
		rt.state = OutputState::Error;
		rt.lastError = keyCheck == KeyCheck::Empty ? T("Error.NoKey") : T("Error.KeyShape");
		emit outputFailed(id, rt.lastError);
		emit changed();
		return;
	}

	// Recreate everything for a clean start with the current settings.
	destroyRuntime(rt);

	const bool onMainCanvas = d->canvasUuid.isEmpty();
	video_t *video = obs_get_video();
	if (!onMainCanvas) {
		CanvasInfo info;
		if (!rt.canvas.acquire(d->canvasUuid) || !findCanvas(d->canvasUuid, &info)) {
			rt.state = OutputState::Error;
			rt.lastError = T("Error.CanvasMissing");
			emit outputFailed(id, rt.lastError);
			emit changed();
			return;
		}
		rt.canvasName = info.name;
		video = rt.canvas.video();
	}

	obs_data_t *serviceSettings = obs_data_create();
	obs_data_set_string(serviceSettings, "server", d->server.trimmed().toUtf8().constData());
	obs_data_set_string(serviceSettings, "key", key.c_str());
	obs_data_set_bool(serviceSettings, "use_auth", false);
	secrets::wipe(key);
	const QByteArray name = QStringLiteral("BluFox Live: %1").arg(d->displayName()).toUtf8();
	rt.service = obs_service_create_private("rtmp_custom", name.constData(), serviceSettings);
	obs_data_release(serviceSettings);

	rt.output = obs_output_create("rtmp_output", name.constData(), nullptr, nullptr);
	if (!rt.service || !rt.output) {
		destroyRuntime(rt);
		rt.state = OutputState::Error;
		rt.lastError = T("Error.Generic");
		emit changed();
		return;
	}
	obs_output_set_service(rt.output, rt.service);
	obs_output_set_reconnect_settings(rt.output, 25, 3);
	if (!onMainCanvas)
		obs_output_set_media(rt.output, video, obs_get_audio());
	if (d->delaySeconds > 0)
		obs_output_set_delay(rt.output, static_cast<uint32_t>(d->delaySeconds), OBS_OUTPUT_DELAY_PRESERVE);

	rt.ctx = new SignalContext{this, id};
	signal_handler_t *sh = obs_output_get_signal_handler(rt.output);
	signal_handler_connect(sh, "start", signalStart, rt.ctx);
	signal_handler_connect(sh, "stop", signalStop, rt.ctx);
	signal_handler_connect(sh, "reconnect", signalReconnect, rt.ctx);
	signal_handler_connect(sh, "reconnect_success", signalReconnectSuccess, rt.ctx);

	// Fresh, not cached: this decides whether we can share the main encoder.
	const MainStreamInfo main = computeMainStream();
	rt.decision = decideEncoder(d->platform, d->encoderMode, wantedSettings(*d), main.encoder, onMainCanvas);

	obs_encoder_t *mainVideo = nullptr;
	obs_encoder_t *mainAudio = nullptr;
	obs_output_t *mainOut = main.active ? obs_frontend_get_streaming_output() : nullptr;
	if (mainOut) {
		mainVideo = obs_output_get_video_encoder(mainOut);
		mainAudio = obs_output_get_audio_encoder(mainOut, 0);
	}

	if (rt.decision.choice == EncoderChoice::ShareMain && mainVideo) {
		obs_output_set_video_encoder(rt.output, mainVideo);
		rt.hardware = main.hardwareEncoder;
	} else {
		if (rt.decision.choice == EncoderChoice::ShareMain) {
			rt.decision.choice = EncoderChoice::OwnEncoder;
			rt.decision.reason = EncoderReason::MainNotAvailable;
		}
		const QByteArray encId = d->encoderId.toUtf8();
		const char *videoId = obs_get_encoder_codec(encId.constData()) ? encId.constData() : "obs_x264";
		rt.hardware = isHardwareEncoderId(videoId);
		obs_data_t *vs = obs_data_create();
		obs_data_set_string(vs, "rate_control", "CBR");
		obs_data_set_int(vs, "bitrate", rt.decision.effective.bitrateKbps);
		obs_data_set_int(vs, "keyint_sec", 2);
		const QByteArray vname = QStringLiteral("BluFox Live video: %1").arg(d->displayName()).toUtf8();
		rt.ownVideo = obs_video_encoder_create(videoId, vname.constData(), vs, nullptr);
		obs_data_release(vs);
		if (rt.ownVideo) {
			obs_encoder_set_video(rt.ownVideo, video);
			const struct video_output_info *voi = video_output_get_info(video);
			const uint32_t baseHeight = voi ? voi->height : 0;
			if (rt.decision.effective.height > 0 &&
			    static_cast<uint32_t>(rt.decision.effective.height) < baseHeight)
				obs_encoder_set_scaled_size(rt.ownVideo,
							    static_cast<uint32_t>(rt.decision.effective.width),
							    static_cast<uint32_t>(rt.decision.effective.height));
			obs_output_set_video_encoder(rt.output, rt.ownVideo);
		}
	}

	// The main audio encoder is shared only when this output wants the same track.
	if (mainAudio && d->audioTrack == main.audioTrack) {
		obs_output_set_audio_encoder(rt.output, mainAudio, 0);
	} else {
		obs_data_t *as = obs_data_create();
		obs_data_set_int(as, "bitrate", d->audioKbps > 0 ? d->audioKbps : 160);
		const QByteArray aname = QStringLiteral("BluFox Live audio: %1").arg(d->displayName()).toUtf8();
		const size_t mixer = static_cast<size_t>(qBound(1, d->audioTrack, 6) - 1);
		rt.ownAudio = obs_audio_encoder_create(audioEncoderId(), aname.constData(), as, mixer, nullptr);
		obs_data_release(as);
		if (rt.ownAudio) {
			obs_encoder_set_audio(rt.ownAudio, obs_get_audio());
			obs_output_set_audio_encoder(rt.output, rt.ownAudio, 0);
		}
	}
	if (mainOut)
		obs_output_release(mainOut);

	rt.startedWithObs = withObs;
	rt.lastError.clear();
	if (!obs_output_start(rt.output)) {
		rt.state = OutputState::Error;
		const char *err = obs_output_get_last_error(rt.output);
		rt.lastError = err && *err ? QString::fromUtf8(err).left(200) : T("Error.Generic");
		obs_log(LOG_WARNING, "output for a %s destination did not start", platformInfo(d->platform).id);
		emit outputFailed(id, rt.lastError);
	}
	emit changed();
}

void OutputManager::stop(const QString &id)
{
	auto it = runtimes_.find(id);
	if (it == runtimes_.end())
		return;
	Runtime &rt = *it->second;
	if (rt.keyPending || !rt.output) {
		// Not started yet: the pending start sees this and gives up.
		rt.state = OutputState::Off;
		emit changed();
		return;
	}
	if (obs_output_active(rt.output)) {
		rt.state = OutputState::Stopping;
		obs_output_stop(rt.output);
	} else {
		rt.state = OutputState::Off;
	}
	emit changed();
}

void OutputManager::restart(const QString &id)
{
	auto it = runtimes_.find(id);
	if (it == runtimes_.end() || !it->second->output || !obs_output_active(it->second->output)) {
		reloadConfig();
		return;
	}
	it->second->restartPending = true;
	stop(id);
}

void OutputManager::stopAll()
{
	for (auto &entry : runtimes_)
		stop(entry.first);
}

void OutputManager::destroyRuntime(Runtime &rt)
{
	if (rt.output) {
		signal_handler_t *sh = obs_output_get_signal_handler(rt.output);
		signal_handler_disconnect(sh, "start", signalStart, rt.ctx);
		signal_handler_disconnect(sh, "stop", signalStop, rt.ctx);
		signal_handler_disconnect(sh, "reconnect", signalReconnect, rt.ctx);
		signal_handler_disconnect(sh, "reconnect_success", signalReconnectSuccess, rt.ctx);
		if (obs_output_active(rt.output))
			obs_output_force_stop(rt.output);
		obs_output_release(rt.output);
		rt.output = nullptr;
	}
	delete rt.ctx;
	rt.ctx = nullptr;
	if (rt.service) {
		obs_service_release(rt.service);
		rt.service = nullptr;
	}
	if (rt.ownVideo) {
		obs_encoder_release(rt.ownVideo);
		rt.ownVideo = nullptr;
	}
	if (rt.ownAudio) {
		obs_encoder_release(rt.ownAudio);
		rt.ownAudio = nullptr;
	}
	rt.canvas.reset();
	rt.canvasName.clear();
	rt.prev = rt.cur = FrameCounters();
	rt.windowAtMs = 0;
	rt.drops = DropDiagnosis();
}

void OutputManager::releaseAll()
{
	for (auto &entry : runtimes_)
		destroyRuntime(*entry.second);
	runtimes_.clear();
	Config::instance().wipeSessionKeys();
}

void OutputManager::reloadConfig()
{
	for (auto it = runtimes_.begin(); it != runtimes_.end();) {
		Runtime &rt = *it->second;
		const bool removed = Config::instance().find(it->first) == nullptr;
		const bool active = rt.output && obs_output_active(rt.output);
		if (removed && active)
			stop(it->first);
		if (!active) {
			destroyRuntime(rt);
			if (removed) {
				it = runtimes_.erase(it);
				continue;
			}
			rt.state = OutputState::Off;
			rt.lastError.clear();
		}
		++it;
	}
	emit changed();
}

void OutputManager::onMainStarting()
{
	emit changed();
}

void OutputManager::onMainStarted()
{
	mainCacheAtMs_ = 0;
	mainActive_ = true;
	mainLiveSinceMs_ = nowMs();
	for (const auto &d : Config::instance().destinations)
		if (d.enabled && d.startWithObs)
			start(d.id, true);
	updateLive();
	emit changed();
}

void OutputManager::onMainStopping()
{
	for (auto &entry : runtimes_)
		if (entry.second->startedWithObs)
			stop(entry.first);
}

void OutputManager::onMainStopped()
{
	mainCacheAtMs_ = 0;
	mainActive_ = false;
	mainLiveSinceMs_ = 0;
	updateLive();
	emit changed();
}

QVector<OutputStatus> OutputManager::statuses() const
{
	QVector<OutputStatus> list;
	if (!frontendReady_)
		return list;
	const MainStreamInfo main = mainStream();

	OutputStatus m;
	m.isMain = true;
	m.platform = main.platform;
	m.name = main.platform == Platform::Custom ? T("Main.Name")
						   : QString::fromUtf8(platformInfo(main.platform).displayName);
	m.video = main.encoder.video;
	m.audioKbps = main.audioKbps;
	m.liveSinceMs = mainLiveSinceMs_;
	if (obs_output_t *out = obs_frontend_get_streaming_output()) {
		if (obs_output_active(out)) {
			m.state = obs_output_reconnecting(out) ? OutputState::Reconnecting : OutputState::Live;
			m.droppedFrames = obs_output_get_frames_dropped(out);
			m.totalFrames = obs_output_get_total_frames(out);
			m.congestion = obs_output_get_congestion(out);
		}
		obs_output_release(out);
	}
	m.drops = mainDrops_;
	m.hardwareEncoder = main.hardwareEncoder;
	m.notSetUp = !main.streamConfigured && m.state == OutputState::Off;
	list.push_back(m);

	const qint64 nowS = nowMs() / 1000;
	for (const auto &d : Config::instance().destinations) {
		OutputStatus s;
		s.id = d.id;
		s.name = d.displayName();
		s.platform = d.platform;
		s.enabled = d.enabled;
		s.audioKbps = d.audioKbps;
		s.encoderMode = d.encoderMode;
		s.mainNeed = mainStreamNeed(d.encoderMode, d.startWithObs, d.canvasUuid.isEmpty(),
					    main.streamConfigured, main.active);
		auto it = runtimes_.find(d.id);
		if (it != runtimes_.end()) {
			Runtime &rt = *it->second;
			s.state = rt.state;
			s.lastError = rt.lastError;
			s.liveSinceMs = rt.liveSinceMs;
			s.keepsReconnecting = rt.reconnects.keepsReconnecting(nowS);
			s.drops = rt.drops;
			s.canvasName = rt.canvasName;
			s.hardwareEncoder = rt.hardware;
			if (rt.output && obs_output_active(rt.output)) {
				s.droppedFrames = obs_output_get_frames_dropped(rt.output);
				s.totalFrames = obs_output_get_total_frames(rt.output);
				s.congestion = obs_output_get_congestion(rt.output);
				s.video = rt.decision.effective;
				s.sharesMainEncoder = rt.decision.choice == EncoderChoice::ShareMain;
				s.encoderReason = rt.decision.reason;
				if (mainActive_ && s.sharesMainEncoder)
					s.audioKbps = main.audioKbps;
				list.push_back(s);
				continue;
			}
		}
		const EncoderDecision preview = previewDecision(d, main);
		if (!d.canvasUuid.isEmpty()) {
			CanvasInfo info;
			s.canvasName = findCanvas(d.canvasUuid, &info) ? info.name : T("Error.CanvasMissing");
		}
		s.hardwareEncoder = preview.choice == EncoderChoice::ShareMain
					    ? main.hardwareEncoder
					    : isHardwareEncoderId(d.encoderId.toStdString());
		s.video = preview.effective;
		s.sharesMainEncoder = preview.choice == EncoderChoice::ShareMain;
		s.encoderReason = preview.reason;
		list.push_back(s);
	}
	return list;
}

namespace {

FrameCounters readCounters(obs_output_t *out)
{
	FrameCounters c;
	c.networkDropped = obs_output_get_frames_dropped(out);
	c.networkTotal = obs_output_get_total_frames(out);
	if (video_t *video = obs_output_video(out)) {
		c.encoderSkipped = video_output_get_skipped_frames(video);
		c.encoderTotal = video_output_get_total_frames(video);
	}
	c.renderLagged = obs_get_lagged_frames();
	c.renderTotal = obs_get_total_frames();
	return c;
}

// Diagnoses over the last one to two minutes, so old trouble fades away.
void slideWindow(FrameCounters &prev, FrameCounters &cur, qint64 &windowAt, const FrameCounters &now, qint64 nowMs_,
		 DropDiagnosis &out)
{
	if (windowAt == 0) {
		prev = cur = now;
		windowAt = nowMs_;
	} else if (nowMs_ - windowAt >= 60000) {
		prev = cur;
		cur = now;
		windowAt = nowMs_;
	}
	out = diagnoseDrops(now, prev);
}

} // namespace

void OutputManager::updateStats()
{
	if (!frontendReady_)
		return;
	const qint64 now = nowMs();
	for (auto &entry : runtimes_) {
		Runtime &rt = *entry.second;
		if (!rt.output || !obs_output_active(rt.output)) {
			rt.drops = DropDiagnosis();
			continue;
		}
		slideWindow(rt.prev, rt.cur, rt.windowAtMs, readCounters(rt.output), now, rt.drops);
	}
	obs_output_t *main = obs_frontend_get_streaming_output();
	if (main && obs_output_active(main)) {
		slideWindow(mainPrev_, mainCur_, mainWindowAtMs_, readCounters(main), now, mainDrops_);
	} else {
		mainPrev_ = mainCur_ = FrameCounters();
		mainWindowAtMs_ = 0;
		mainDrops_ = DropDiagnosis();
	}
	if (main)
		obs_output_release(main);
}

std::map<QString, uint64_t> OutputManager::sentBytes() const
{
	std::map<QString, uint64_t> out;
	if (!frontendReady_)
		return out;
	for (const auto &entry : runtimes_) {
		const Runtime &rt = *entry.second;
		if (rt.output && obs_output_active(rt.output))
			out[entry.first] = obs_output_get_total_bytes(rt.output);
	}
	if (obs_output_t *main = obs_frontend_get_streaming_output()) {
		if (obs_output_active(main))
			out[QStringLiteral("__main__")] = obs_output_get_total_bytes(main);
		obs_output_release(main);
	}
	return out;
}

QStringList OutputManager::livePlatformIds() const
{
	QStringList ids;
	if (mainActive_)
		ids << QString::fromUtf8(platformInfo(mainStream().platform).id);
	for (const auto &entry : runtimes_) {
		if (entry.second->state == OutputState::Live || entry.second->state == OutputState::Reconnecting) {
			if (const Destination *d = Config::instance().find(entry.first))
				ids << QString::fromUtf8(platformInfo(d->platform).id);
		}
	}
	ids.removeDuplicates();
	return ids;
}

qint64 OutputManager::liveSinceMs() const
{
	qint64 since = mainLiveSinceMs_;
	for (const auto &entry : runtimes_)
		if (entry.second->liveSinceMs > 0 && (since == 0 || entry.second->liveSinceMs < since))
			since = entry.second->liveSinceMs;
	return since;
}

void OutputManager::updateLive()
{
	bool live = mainActive_;
	for (const auto &entry : runtimes_)
		if (entry.second->state == OutputState::Live || entry.second->state == OutputState::Reconnecting)
			live = true;
	if (live != wasLive_) {
		wasLive_ = live;
		emit liveChanged(live);
	}
}

void OutputManager::onSignal(const QString &id, const QString &what, long long code)
{
	auto it = runtimes_.find(id);
	if (it == runtimes_.end())
		return;
	Runtime &rt = *it->second;
	const qint64 nowS = nowMs() / 1000;
	if (what == "start") {
		rt.state = OutputState::Live;
		rt.liveSinceMs = nowMs();
		rt.reconnects.reset();
	} else if (what == "stop") {
		rt.liveSinceMs = 0;
		if (code == OBS_OUTPUT_SUCCESS && rt.restartPending) {
			rt.restartPending = false;
			const bool withObs = rt.startedWithObs;
			// Start again on the next turn, after libobs has finished stopping.
			QTimer::singleShot(0, this, [this, id, withObs] { start(id, withObs); });
			rt.state = OutputState::Starting;
		} else if (code == OBS_OUTPUT_SUCCESS) {
			rt.state = OutputState::Off;
		} else {
			rt.restartPending = false;
			rt.state = OutputState::Error;
			rt.lastError = stopMessage(code, rt.output);
			emit outputFailed(id, rt.lastError);
		}
	} else if (what == "reconnect") {
		rt.state = OutputState::Reconnecting;
		rt.reconnects.record(nowS);
	} else if (what == "reconnect_success") {
		rt.state = OutputState::Live;
	}
	updateLive();
	emit changed();
}

// libobs calls these on its own threads; move to the Qt main thread.
void OutputManager::signalStart(void *data, calldata_t *)
{
	auto *ctx = static_cast<SignalContext *>(data);
	OutputManager *m = ctx->manager;
	const QString id = ctx->id;
	QMetaObject::invokeMethod(m, [m, id] { m->onSignal(id, "start", 0); }, Qt::QueuedConnection);
}

void OutputManager::signalStop(void *data, calldata_t *cd)
{
	auto *ctx = static_cast<SignalContext *>(data);
	OutputManager *m = ctx->manager;
	const QString id = ctx->id;
	const long long code = calldata_int(cd, "code");
	QMetaObject::invokeMethod(m, [m, id, code] { m->onSignal(id, "stop", code); }, Qt::QueuedConnection);
}

void OutputManager::signalReconnect(void *data, calldata_t *)
{
	auto *ctx = static_cast<SignalContext *>(data);
	OutputManager *m = ctx->manager;
	const QString id = ctx->id;
	QMetaObject::invokeMethod(m, [m, id] { m->onSignal(id, "reconnect", 0); }, Qt::QueuedConnection);
}

void OutputManager::signalReconnectSuccess(void *data, calldata_t *)
{
	auto *ctx = static_cast<SignalContext *>(data);
	OutputManager *m = ctx->manager;
	const QString id = ctx->id;
	QMetaObject::invokeMethod(m, [m, id] { m->onSignal(id, "reconnect_success", 0); }, Qt::QueuedConnection);
}

} // namespace blufox
