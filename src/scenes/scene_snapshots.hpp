// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures of OBS scenes for the dock's tiles, drawn by OBS's own renderer.
//
// The pictures are made on OBS's graphics thread, right after it rendered a
// frame (obs_add_main_rendered_callback), and read back one frame later, so
// neither OBS's video nor the dock ever waits for them. Finished pictures
// arrive on the UI thread through ready().
#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <obs.h>

#include <deque>
#include <mutex>
#include <vector>

namespace blufox {

class SceneSnapshots : public QObject {
	Q_OBJECT

public:
	static SceneSnapshots &instance();
	// After OBS has loaded, and before it shuts down.
	void start();
	void stop();
	// Asks for a picture of 'scene' at 'width' pixels (16:9). A request for a
	// scene already waiting replaces it.
	void request(const QString &scene, int width);

signals:
	void ready(const QString &scene, const QImage &image);

private:
	SceneSnapshots() = default;
	static void rendered(void *param);
	void renderJobs();

	struct Job {
		QString scene;
		uint32_t width = 0;
		uint32_t height = 0;
	};
	struct Staged {
		QString scene;
		uint32_t width = 0;
		uint32_t height = 0;
		gs_stagesurf_t *surface = nullptr;
	};

	std::mutex mutex_;
	std::deque<Job> pending_; // guarded by mutex_
	bool running_ = false;
	// Graphics thread only.
	std::vector<Staged> staged_;
	gs_texrender_t *texrender_ = nullptr;
};

} // namespace blufox
