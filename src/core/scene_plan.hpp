// SPDX-License-Identifier: GPL-2.0-or-later
// "Build my scenes": what goes into each scene template, where, and how big.
// Pure C++17 (no OBS, no Qt), so the plan is unit tested on its own.
//
// Everything is placed on a 1920 x 1080 reference canvas ("units"); the OBS
// side scales it to the real canvas. BluFox Live overlay pages are see-through
// 1920 x 1080 pages that place their own content (chat on the right, the goal
// bottom left, ...), so an overlay is a full-canvas browser source. Only where
// a template needs room (the camera under the chat in Gameplay) the chat page
// is cropped and shifted; its content keeps its size.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace blufox {

constexpr double kRefWidth = 1920.0;
constexpr double kRefHeight = 1080.0;

enum class SceneTemplate { StartingSoon, Gameplay, JustChatting, BeRightBack, Ending };
constexpr SceneTemplate kAllTemplates[] = {SceneTemplate::StartingSoon, SceneTemplate::Gameplay,
					   SceneTemplate::JustChatting, SceneTemplate::BeRightBack,
					   SceneTemplate::Ending};

// Stable ids, stored in the scene collection ("gameplay") and used in locale keys.
const char *templateId(SceneTemplate t);
std::optional<SceneTemplate> parseTemplateId(std::string_view id);

enum class OverlayKind { Alerts, Goal, Chat, Events, Leaderboard };
const char *overlayKindId(OverlayKind k);
std::optional<OverlayKind> parseOverlayKind(std::string_view id);

// What the Game dropdown picked.
enum class GameMode {
	None,          // "No game" (chatting-only streams)
	AnyFullscreen, // game capture, any fullscreen application (Windows)
	Window,        // game capture of one window (Windows)
	Screen,        // the whole screen (monitor / screen capture)
};

struct Rect {
	double x = 0, y = 0, w = 0, h = 0;
	double right() const { return x + w; }
	double bottom() const { return y + h; }
	bool empty() const { return w <= 0 || h <= 0; }
};

// Pixels cut from the source's edges before it is placed (OBS crop).
struct Crop {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool none() const { return left == 0 && top == 0 && right == 0 && bottom == 0; }
};

enum class PartRole {
	Background, // a solid colour behind everything
	Title,      // big centred text
	Subtitle,   // the line under it
	Game,       // game, window or screen capture
	Camera,
	Overlay, // a BluFox Live overlay page (browser source)
};

// How a source fills its rectangle.
enum class Fit {
	Stretch, // exactly the rectangle (colour, overlay pages)
	Contain, // as big as fits, centred, aspect kept (game, camera)
	Shrink,  // only made smaller when too big, centred (text)
};

struct PlannedPart {
	// Unique within the scene ("camera", "overlay:chat", "title"). Used to find
	// the item again when the layout is applied a second time.
	std::string key;
	PartRole role = PartRole::Background;
	Fit fit = Fit::Stretch;
	Rect rect; // where it goes, in units
	Crop crop; // in source pixels (overlay pages: page pixels)
	// Overlays
	OverlayKind overlay = OverlayKind::Alerts;
	std::string overlayId;
	// Text: a locale key the OBS side translates; size in units.
	std::string textKey;
	int textSize = 0;
	uint32_t color = 0; // 0xRRGGBB for backgrounds and text
};

struct ScenePlan {
	SceneTemplate tpl = SceneTemplate::Gameplay;
	std::vector<PlannedPart> parts; // bottom to top
};

// One overlay of the channel, as the layout from BluFox lists it.
struct PlanOverlay {
	std::string id;
	OverlayKind kind = OverlayKind::Alerts;
	bool enabled = true;
	bool hasUrl = false;
	// A chat overlay that also shows YouTube chat: never put on a stream that
	// may go to Twitch (Twitch's terms forbid other platforms' chat there).
	bool combinedChat = false;
};

struct PlanInput {
	std::vector<SceneTemplate> templates;
	bool camera = false;
	GameMode game = GameMode::AnyFullscreen;
	std::vector<PlanOverlay> overlays;
};

struct PlanResult {
	std::vector<ScenePlan> scenes;    // in the order of kAllTemplates
	bool skippedCombinedChat = false; // a chat overlay with YouTube was left out
	int overlaysUsed = 0;             // distinct overlays placed in any scene
};

PlanResult planScenes(const PlanInput &in);

// The overlay used for a kind: the first one that is on, has a link and may be
// shown (not combined chat). Null when there is none.
const PlanOverlay *pickOverlay(const std::vector<PlanOverlay> &overlays, OverlayKind kind);

// Where an overlay page draws its content, in page pixels (1920 x 1080).
Rect overlayContentRect(OverlayKind kind);

// Where 'pagePart' of a part's source ends up on the canvas: the crop is
// applied, then the rest is placed at the part's rectangle (1:1 for overlay
// pages). Empty when the crop cuts it away.
Rect placedRect(const PlannedPart &part, const Rect &sourceRect, double sourceWidth = kRefWidth,
		double sourceHeight = kRefHeight);

// The canvas rectangle in which a part's source is visible (with crop).
Rect visibleRect(const PlannedPart &part);

// The scene names the OBS side uses, by locale key: "Scenes.Template.gameplay".
std::string templateNameKey(SceneTemplate t);

// Why BluFox's overlays (GET /api/v1/obs/layout) didn't load, from the answer.
// The scenes are built without overlays in every case.
enum class LayoutError {
	None,
	NeedsReconnect, // 401, or 403 insufficient_scope: the connection can't read overlays
	NotAllowed,     // 403 otherwise: the person's role doesn't allow the overlays
	NotOnServer,    // 404: this BluFox doesn't offer the overlays yet
	Unreachable,    // no answer (network), a server error, or not a layout
};

// 'status' 0 or below: no HTTP answer. 'parsed': the 200 body was a layout.
// 'errorCode': the "error" field of a 403 body.
LayoutError layoutError(int status, bool parsed, std::string_view errorCode);

} // namespace blufox
