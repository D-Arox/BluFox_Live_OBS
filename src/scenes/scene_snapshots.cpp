// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_snapshots.hpp"

#include <obs.hpp>

#include <QMetaObject>

namespace blufox {

namespace {

// At most this many pictures are drawn per OBS frame, so a frame never gets slow.
constexpr size_t kPerFrame = 2;
constexpr int kMaxWidth = 640;

} // namespace

SceneSnapshots &SceneSnapshots::instance()
{
	static SceneSnapshots *s = new SceneSnapshots();
	return *s;
}

void SceneSnapshots::start()
{
	if (running_)
		return;
	running_ = true;
	obs_add_main_rendered_callback(&SceneSnapshots::rendered, this);
}

void SceneSnapshots::stop()
{
	if (!running_)
		return;
	running_ = false;
	obs_remove_main_rendered_callback(&SceneSnapshots::rendered, this);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		pending_.clear();
	}
	obs_enter_graphics();
	for (Staged &s : staged_)
		gs_stagesurface_destroy(s.surface);
	staged_.clear();
	if (texrender_)
		gs_texrender_destroy(texrender_);
	texrender_ = nullptr;
	obs_leave_graphics();
}

void SceneSnapshots::request(const QString &scene, int width)
{
	if (!running_ || scene.isEmpty() || width <= 0)
		return;
	Job job;
	job.scene = scene;
	job.width = static_cast<uint32_t>(qMin(width, kMaxWidth));
	job.height = qMax<uint32_t>(1, job.width * 9 / 16);
	std::lock_guard<std::mutex> lock(mutex_);
	for (Job &j : pending_) {
		if (j.scene == scene) {
			j = job;
			return;
		}
	}
	pending_.push_back(job);
}

void SceneSnapshots::rendered(void *param)
{
	static_cast<SceneSnapshots *>(param)->renderJobs();
}

void SceneSnapshots::renderJobs()
{
	// First the pictures staged last frame: the copy is done by now, so
	// mapping them doesn't stall.
	for (Staged &s : staged_) {
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		QImage image;
		if (gs_stagesurface_map(s.surface, &data, &linesize)) {
			image = QImage(data, int(s.width), int(s.height), int(linesize), QImage::Format_RGBA8888)
					.convertToFormat(QImage::Format_RGB32);
			gs_stagesurface_unmap(s.surface);
		}
		gs_stagesurface_destroy(s.surface);
		if (!image.isNull()) {
			const QString scene = s.scene;
			QMetaObject::invokeMethod(
				this, [this, scene, image] { emit ready(scene, image); }, Qt::QueuedConnection);
		}
	}
	staged_.clear();

	std::vector<Job> jobs;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		while (!pending_.empty() && jobs.size() < kPerFrame) {
			jobs.push_back(pending_.front());
			pending_.pop_front();
		}
	}
	if (jobs.empty())
		return;
	if (!texrender_)
		texrender_ = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	if (!texrender_)
		return;
	for (const Job &job : jobs) {
		OBSSourceAutoRelease source = obs_get_source_by_name(job.scene.toUtf8().constData());
		if (!source)
			continue;
		const uint32_t sw = obs_source_get_width(source);
		const uint32_t sh = obs_source_get_height(source);
		if (sw == 0 || sh == 0)
			continue;
		gs_texrender_reset(texrender_);
		if (!gs_texrender_begin(texrender_, job.width, job.height))
			continue;
		vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
		gs_ortho(0.0f, float(sw), 0.0f, float(sh), -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_source_video_render(source);
		gs_blend_state_pop();
		gs_texrender_end(texrender_);
		gs_stagesurf_t *surface = gs_stagesurface_create(job.width, job.height, GS_RGBA);
		if (!surface)
			continue;
		gs_stage_texture(surface, gs_texrender_get_texture(texrender_));
		staged_.push_back({job.scene, job.width, job.height, surface});
		// One texrender is reused: each picture is staged before the next is drawn.
	}
}

} // namespace blufox
