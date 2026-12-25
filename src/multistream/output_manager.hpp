// SPDX-License-Identifier: GPL-2.0-or-later
// Runs the extra outputs (one rtmp_output per destination). Each output gets
// its stream key straight from the credential store and sends it only to the
// destination's own server.
#pragma once

#include "config.hpp"

#include "../core/diagnose.hpp"
#include "../core/quality.hpp"
#include "../core/status.hpp"

#include <obs.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <map>
#include <memory>
#include <string>

namespace blufox {

struct OutputStatus {
	QString id; // empty for the OBS main stream
	QString name;
	Platform platform = Platform::Custom;
	bool isMain = false;
	bool enabled = true;
	OutputState state = OutputState::Off;
	VideoSettings video; // effective settings
	bool sharesMainEncoder = false;
	EncoderReason encoderReason = EncoderReason::UserChoseOwn;
	int droppedFrames = 0;
	int totalFrames = 0;
	float congestion = 0.0f;
	bool keepsReconnecting = false;
	QString lastError;
	qint64 liveSinceMs = 0;
	int audioKbps = 160;
	DropDiagnosis drops; // plain-language cause of dropped/skipped frames
	QString canvasName;  // empty: main canvas
	bool hardwareEncoder = false;
	// Main row only: OBS's own stream has no usable server/key (Settings -> Stream).
	bool notSetUp = false;
	// Destinations only: what is missing while OBS's own stream is not set up.
	MainStreamNeed mainNeed = MainStreamNeed::None;
	EncoderMode encoderMode = EncoderMode::Auto;
};

struct MainStreamInfo {
	bool active = false;
	bool probed = false;
	Platform platform = Platform::Custom;
	QString serviceName;
	// OBS would start its own stream: the service has a server and key
	// (obs_service_can_try_to_connect). When false, OBS's Start Streaming
	// shows its "Missing Stream Setup" dialog instead.
	bool streamConfigured = false;
	MainEncoderInfo encoder;  // encoder.available only while the main stream runs
	VideoSettings configured; // from the profile, also when not streaming
	int audioKbps = 160;
	int audioTrack = 1; // 1..6
	bool hardwareEncoder = false;
	// OBS's Enhanced Broadcasting (multitrack video) is on: the platform, not
	// OBS's own output settings, picks the qualities.
	bool enhancedBroadcasting = false;
};

class OutputManager : public QObject {
	Q_OBJECT

public:
	static OutputManager &instance();

	MainStreamInfo mainStream() const;
	QVector<OutputStatus> statuses() const;
	VideoSettings wantedSettings(const Destination &d) const;
	// The resolution a destination scales from: OBS's output, or its canvas.
	void baseSize(const Destination &d, int *width, int *height) const;
	// The name shown for an output id: "OBS stream" for the main stream (empty id).
	QString outputName(const QString &id) const;
	EncoderDecision previewDecision(const Destination &d) const;
	EncoderDecision previewDecision(const Destination &d, const MainStreamInfo &main) const;

	bool start(const QString &id, bool withObs = false);
	void stop(const QString &id);
	// Stops one output and starts it again with the current settings.
	void restart(const QString &id);
	bool isActive(const QString &id) const;
	bool anyActive() const;
	void stopAll();
	void releaseAll(); // OBS is exiting

	// OBS's frontend is not usable while modules load. Until FINISHED_LOADING,
	// nothing here touches the frontend API and the dock shows a placeholder.
	void setFrontendReady(bool ready);
	bool frontendReady() const { return frontendReady_; }

	// Called from the frontend event callback.
	void onMainStarting();
	void onMainStarted();
	void onMainStopping();
	void onMainStopped();

	// Recreate outputs after the settings changed (only those that are off).
	void reloadConfig();

	QStringList livePlatformIds() const;
	// Bytes each running output has sent so far (obs_output_get_total_bytes),
	// by id; OBS's own stream is "__main__". For the dock's measured bitrate.
	std::map<QString, uint64_t> sentBytes() const;
	qint64 liveSinceMs() const;

signals:
	void changed();
	void liveChanged(bool anyLive);
	void outputFailed(const QString &id, const QString &message);

private:
	struct Runtime;
	struct SignalContext {
		OutputManager *manager;
		QString id;
	};

	OutputManager();
	~OutputManager() override;
	void onSignal(const QString &id, const QString &what, long long code);
	void updateStats();
	void startWithKey(const QString &id, bool withObs, std::string &key);
	MainStreamInfo computeMainStream() const;
	void destroyRuntime(Runtime &rt);
	void updateLive();
	static void signalStart(void *data, calldata_t *cd);
	static void signalStop(void *data, calldata_t *cd);
	static void signalReconnect(void *data, calldata_t *cd);
	static void signalReconnectSuccess(void *data, calldata_t *cd);

	std::map<QString, std::unique_ptr<Runtime>> runtimes_;
	QTimer statsTimer_;
	mutable MainStreamInfo mainCache_;
	mutable qint64 mainCacheAtMs_ = 0;
	FrameCounters mainPrev_, mainCur_;
	qint64 mainWindowAtMs_ = 0;
	DropDiagnosis mainDrops_;
	bool frontendReady_ = false;
	bool mainActive_ = false;
	qint64 mainLiveSinceMs_ = 0;
	bool wasLive_ = false;
};

} // namespace blufox
