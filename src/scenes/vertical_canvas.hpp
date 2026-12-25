// SPDX-License-Identifier: GPL-2.0-or-later
// The vertical (9:16) picture in OBS, when the streamer turned it on in BluFox
// ("Landscape and vertical"): a second picture of 1080 x 1920 with one vertical
// scene per "BluFox Live" scene, made from BluFox's vertical layout (overlays in
// their vertical places, the camera with its crop, the game picture cropped to
// its middle). It follows the program scene: Gameplay on stream shows the
// vertical Gameplay.
//
// - OBS 31.1 and newer: a real OBS canvas named "BluFox vertical" (libobs
//   canvas API). Other parts of OBS can use it, for example Twitch's Enhanced
//   Broadcasting ("additional canvas"), and a BluFox destination can stream it.
// - Older OBS (30.0 to 31.0): private scenes rendered by a view of 1080 x 1920
//   with its own video output, offered to the BluFox destinations as the canvas
//   "BluFox vertical". Nothing of it is saved in the scene collection.
// - Older still: not available.
//
// Chosen when built (the libobs headers) and when run (the running OBS).
#pragma once

#include "layout.hpp"

#include <obs.h>

#include <QString>

#include <utility>
#include <vector>

namespace blufox {

// The id a BluFox destination stores for the view-based picture (older OBS).
constexpr const char *kVerticalViewUuid = "blufox-vertical-view";
constexpr const char *kVerticalName = "BluFox vertical";

class VerticalCanvas {
public:
	enum class Mode { None, Canvas, View };

	static VerticalCanvas &instance();

	// What this OBS can do (compile time and the running OBS's version).
	static Mode supportedMode();

	bool active() const { return mode_ != Mode::None; }
	Mode mode() const { return mode_; }
	// The layout version last built from (0: none).
	int appliedVersion() const { return appliedVersion_; }

	// Builds the vertical scenes from the layout when its vertical picture is on
	// (again from scratch: only scenes and sources this class made are touched),
	// or takes everything away when it is off. Needs the builder's scenes in the
	// current collection.
	void apply(const Layout &layout);
	// The program scene changed: show its vertical scene. Also fits the camera
	// crops again, now that the sources know their size.
	void follow();
	// The collection changed or OBS closes: everything away (the canvas too).
	void shutdown();

	// The view-based picture's video (View mode only).
	video_t *viewVideo() const { return viewVideo_; }

private:
	VerticalCanvas() = default;
	void clearScenes();
	bool ensureContainer();
	obs_source_t *makeScene(const QString &name);
	void build(const Layout &layout);
	void fitCameras();
	void show(obs_source_t *scene);

	Mode mode_ = Mode::None;
	int appliedVersion_ = 0;
	void *canvas_ = nullptr; // obs_canvas_t * (Canvas mode)
	obs_view_t *view_ = nullptr;
	video_t *viewVideo_ = nullptr;
	std::vector<std::pair<SceneTemplate, obs_source_t *>> scenes_; // refs held
	std::vector<obs_source_t *> sources_;                          // browser sources made (refs held)
	obs_source_t *shown_ = nullptr;                                // weak
	// The game and camera items (in scenes held above): fitted to their boxes.
	struct Fitted {
		obs_sceneitem_t *item = nullptr; // weak
		Rect rect;
		bool hasCrop = false;
		CropPercent crop;
	};
	std::vector<Fitted> fitted_;
};

} // namespace blufox
