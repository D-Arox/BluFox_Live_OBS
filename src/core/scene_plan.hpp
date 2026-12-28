// SPDX-License-Identifier: GPL-2.0-or-later
// "Build my scenes": what goes into each scene template, where, and how big.
// Pure C++17 (no OBS, no Qt), so the plan is unit tested on its own.
//
// Everything is placed on a 1920 x 1080 reference canvas ("units"); the OBS
// side scales it to the real canvas. BluFox Live overlay pages are see-through
// 1920 x 1080 pages that place their own content, so an overlay is a
// full-canvas browser source at 0,0 without crop, scale or rotation.
//
// When BluFox sends the scene as the Studio arranged it (GET /obs/layout
// scenes[]), that scene decides: each overlay's page link with ?scene=<id>
// draws its box exactly where the Studio draws it (size, rotation, opacity
// and the scene's chat style included), the camera goes into the scene's
// camera boxes, and the scene's own layers page goes on top. Applying the
// position again in OBS would move the box twice, so overlay parts stay
// full-frame. Only without that (an older BluFox) the templates' own places
// are used.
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

// Other: a kind this plugin has no picture or name of its own for (the overlay
// pack's and Live 3.0's kinds). Its page draws itself like any other.
enum class OverlayKind { Alerts, Goal, Chat, Events, Leaderboard, Other };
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

// The part of a camera's picture that fills its box, in % of the picture.
struct CropPercent {
	double x = 0, y = 0, w = 100, h = 100;
};

// A camera box of a scene from BluFox (frame units), with the part of the
// camera that fills it when one is given (else its middle).
struct CameraBoxIn {
	Rect rect;
	bool hasCrop = false;
	CropPercent crop;
};

enum class PartRole {
	Background, // a solid colour behind everything
	Title,      // big centred text
	Subtitle,   // the line under it
	Game,       // game, window or screen capture
	Camera,
	Overlay, // a BluFox Live overlay page (browser source)
	Layers,  // the scene's own layers page from BluFox (browser source)
	Screen,  // the scene's screen page from BluFox (browser source, under everything)
};

// How a source fills its rectangle.
enum class Fit {
	Stretch, // exactly the rectangle (colour, overlay pages)
	Contain, // as big as fits, centred, aspect kept (game, camera)
	Shrink,  // only made smaller when too big, centred (text)
	Cover, // fills the rectangle, the middle of the source (or 'cover') cropped to its shape (a scene's camera box)
};

struct PlannedPart {
	// Unique within the scene ("camera", "overlay:chat", "title"). Used to find
	// the item again when the layout is applied a second time.
	std::string key;
	PartRole role = PartRole::Background;
	Fit fit = Fit::Stretch;
	Rect rect; // where it goes, in units
	Crop crop; // in source pixels (overlay pages: page pixels)
	// Degrees clockwise around the rectangle's centre (as the Studio rotates).
	// Overlay pages draw their own rotation, so their parts keep 0.
	double rotation = 0;
	bool hidden = false; // added, but switched off (hidden in the Studio)
	// Fit::Cover: the part of the source that fills the rectangle.
	bool hasCover = false;
	CropPercent cover;
	int camera = 0; // Camera: which box of the scene (0, or 1 for Duo's second)
	// Overlays
	OverlayKind overlay = OverlayKind::Alerts;
	std::string overlayId;
	// The scene whose page this is (the link with ?scene=<id>), or empty: the
	// overlay's plain link. Layers: the scene of the layers page.
	std::string sceneId;
	// Where the page draws the box (units, unrotated): for the dialog's
	// painted preview only. Empty: the kind's usual place.
	Rect box;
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

// One overlay of a scene as BluFox's Studio placed it (GET /obs/layout
// scenes[].items).
struct SceneItemIn {
	std::string overlayId;
	Rect box; // units, unrotated
	double rotation = 0;
	double opacity = 100;
	bool hidden = false;
	int z = 0;
	bool hasUrl = false; // a valid page link with ?scene=<id> came with it
};

// One scene as BluFox's Studio arranged it.
struct SceneLayoutIn {
	std::string id; // game, chatting, ... (the page links' ?scene=)
	SceneTemplate tpl = SceneTemplate::Gameplay;
	std::vector<SceneItemIn> items;
	std::vector<CameraBoxIn> cameras;
	bool hasLayers = false;
	// Starting soon / BRB / Ending: BluFox says what draws the screen, so the
	// pages draw the whole picture (no background or text of the builder's own).
	bool screenDrawn = false;
	bool hasScreenPage = false; // a screen page for the bottom came with it
};

struct PlanInput {
	std::vector<SceneTemplate> templates;
	bool camera = false;
	GameMode game = GameMode::AnyFullscreen;
	std::vector<PlanOverlay> overlays;
	// The scenes from BluFox (empty: an older BluFox; the templates' places).
	std::vector<SceneLayoutIn> scenes;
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

// The template's scene as BluFox's Studio arranged it: the template's own
// background, game and text (not when BluFox draws the screen: then its screen
// page, if any, at the bottom), then the camera boxes (when there is a camera),
// every overlay of the scene bottom to top (z) as a full-frame page with the
// scene's link, and the scene's layers page on top. Only overlays that are on,
// have links and may be shown are placed (never a chat with YouTube chat).
// 'used' collects the overlay ids placed; 'skippedCombined' is set when a chat
// with YouTube chat was left out.
ScenePlan planLayoutScene(const SceneLayoutIn &layout, const PlanInput &in, std::vector<std::string> &used,
			  bool &skippedCombined);

// The crop (source pixels) that makes a source of sw x sh fill 'box' without
// stretching: the given % of the picture, or (no crop given) its middle.
// The part left is then scaled to the box.
Crop coverCrop(double sw, double sh, const Rect &box, bool hasCrop, const CropPercent &crop);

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
