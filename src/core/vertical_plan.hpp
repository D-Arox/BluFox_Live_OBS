// SPDX-License-Identifier: GPL-2.0-or-later
// The vertical (9:16) picture: what goes into each vertical scene and where.
// BluFox sends, per scene, the overlays in their vertical places (each page
// draws its own box inside a see-through 1080 x 1920 page, so an overlay is a
// full-frame browser source), the camera boxes with the part of the camera
// that fills them, and the scene's own layers page. The game picture of the
// landscape scene fills the tall frame, cropped to its middle.
// Pure C++17 (no OBS, no Qt), so it is unit tested on its own.
#pragma once

#include "scene_plan.hpp"

#include <optional>
#include <string>
#include <vector>

namespace blufox {

constexpr double kVerticalWidth = 1080.0;
constexpr double kVerticalHeight = 1920.0;

// The part of a camera's picture that fills its box, in % of the picture.
struct CropPercent {
	double x = 0, y = 0, w = 100, h = 100;
};

struct VerticalCameraIn {
	Rect rect; // in vertical units (1080 x 1920)
	bool hasCrop = false;
	CropPercent crop;
};

struct VerticalItemIn {
	std::string overlayId;
	bool hidden = false;
	int z = 0;
	bool hasUrl = false; // a valid vertical page link came with it
};

struct VerticalSceneIn {
	std::optional<SceneTemplate> tpl; // null: the streamer's own scene (not built)
	std::vector<VerticalItemIn> items;
	std::vector<VerticalCameraIn> cameras;
	bool hasLayers = false;
};

enum class VerticalRole { Game, Camera, Overlay, Layers };

struct VerticalPart {
	std::string key; // unique within the scene: "game", "camera:0", "overlay:<id>", "layers"
	VerticalRole role = VerticalRole::Overlay;
	Rect rect;       // vertical units
	int camera = -1; // Camera: which one
	std::string overlayId;
	bool hidden = false; // drawn by nothing: the item is added hidden
	bool hasCrop = false;
	CropPercent crop;
};

struct VerticalScenePlan {
	SceneTemplate tpl = SceneTemplate::Gameplay;
	std::vector<VerticalPart> parts; // bottom to top
};

// The parts of one vertical scene. 'overlays': the channel's overlays (only
// ones that are on, have a link and may be shown are placed: a chat with
// YouTube chat never, because the vertical picture can go to Twitch).
// 'hasGame': the landscape scene has a game, window or screen capture.
// Empty plan (no parts) for the streamer's own scenes.
VerticalScenePlan planVerticalScene(const VerticalSceneIn &in, const std::vector<PlanOverlay> &overlays, bool hasGame);

// The crop (source pixels) that makes a source of sw x sh fill 'box' without
// stretching: the given % of the picture, or (no crop given) its middle.
// The part left is then scaled to the box.
Crop coverCrop(double sw, double sh, const Rect &box, bool hasCrop, const CropPercent &crop);

} // namespace blufox
