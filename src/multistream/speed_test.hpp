// SPDX-License-Identifier: GPL-2.0-or-later
// The wizard's upload test (see core/speedtest.hpp): a short timed test
// stream to the user's own Twitch ingest in Twitch's bandwidth test mode.
// Twitch takes the video but does not show it on the channel. Nothing goes
// to BluFox or to any speed test service. Runs only when nothing is live,
// because the same stream key would end a running stream.
#pragma once

#include "../core/speedtest.hpp"

#include <obs.h>

#include <QObject>
#include <QString>
#include <QTimer>

#include <string>
#include <vector>

namespace blufox {

class SpeedTest : public QObject {
	Q_OBJECT

public:
	static SpeedTest &instance();

	// Why the test can't run right now (None: it can) and what it would use.
	SpeedTestBlock check(SpeedTestSource *source = nullptr) const;
	// Starts the test, ramping up from 'plannedTotalKbps' (what Go live would
	// send) to kSpeedTestCeilingKbps. False when it can't run (see check()).
	bool start(int plannedTotalKbps);
	// Stops a running test; 'failed' is emitted with SpeedTest.Cancelled.
	void cancel();
	bool running() const { return running_; }

signals:
	// 'permille' of the longest possible test has passed; it sends 'kbps' now.
	void progress(int permille, int kbps);
	void finished(blufox::SpeedResult result);
	void failed(const QString &textKey);

private:
	SpeedTest();
	SpeedTestPlan plan(QString *destinationId) const;
	void begin(const std::string &server, std::string &key);
	void sample();
	void setBitrate(int kbps);
	void finish(const std::vector<SpeedSample> &samples);
	void fail(const QString &textKey);
	void teardown();
	static void onStop(void *data, calldata_t *cd);

	obs_output_t *output_ = nullptr;
	obs_service_t *service_ = nullptr;
	obs_encoder_t *video_ = nullptr;
	obs_encoder_t *audio_ = nullptr;
	QTimer timer_;
	qint64 startMs_ = 0;
	std::vector<SpeedSample> samples_;
	bool running_ = false;
	std::vector<int> ladder_; // the rates it steps through
	size_t step_ = 0;         // the one it sends now
	// Readings of the steps already done (all clean: it only steps up after
	// a clean one). They still count when the connection drops later.
	size_t doneSamples_ = 0;
};

} // namespace blufox
