// SPDX-License-Identifier: GPL-2.0-or-later
// The layout from BluFox (GET /obs/layout, docs/API.md): the channel's BluFox
// Live overlays with their private links, the version of the web's last
// "Send to OBS", and every scene as the Studio arranged it (landscape and
// vertical: each overlay's box and its page link for that scene, the camera
// boxes, the transition, the scene's own layers page). Parsed strictly: anything unexpected is dropped, and a link
// that is not a BluFox Live overlay page never reaches OBS. Only needs QtCore,
// so parsing is unit tested.
//
// The overlay links carry a personal key. They are kept only inside OBS's
// own scene collection (as browser source URLs) and are never logged.
#pragma once

#include "../core/scene_plan.hpp"
#include "../core/vertical_plan.hpp"

#include <QByteArray>
#include <QString>
#include <QVector>

#include <optional>
#include <vector>

namespace blufox {

constexpr int kLayoutMaxOverlays = 50;

struct LayoutOverlay {
	QString id;
	OverlayKind kind = OverlayKind::Alerts;
	QString kindId; // BluFox's kind ("hype" for OverlayKind::Other)
	QString name;
	bool enabled = true;
	QString url; // empty: no link (not allowed, or not a valid overlay page)
	bool combinedChat = false;
};

// One overlay of a scene: its box (frame px, unrotated) as the Studio draws it,
// and the page link for that scene, which draws exactly that box.
struct LayoutSceneItem {
	QString overlayId;
	QString url; // empty: no link, or not that scene's overlay page
	Rect box;
	double rotation = 0;
	double opacity = 100;
	bool hidden = false;
	int z = 0;
};
using LayoutVerticalItem = LayoutSceneItem;

// One scene as the Studio arranged it (BluFox: scenes[]), 1920 x 1080.
struct LayoutScene {
	QString id;         // game, chatting, ... or c-... for the streamer's own
	QString templateId; // the plugin template ("gameplay"), empty for own scenes
	QString name;       // the streamer's own scenes' name
	QVector<LayoutSceneItem> items;
	QVector<CameraBoxIn> cameras;
	// The transition into the scene; empty kind: none sent.
	QString transitionKind; // "cut" or "fade"
	int transitionMs = 0;
	QString layersUrl; // empty: none, or not that scene's layers page
	// What draws the screen of Starting soon / BRB / Ending ("placed", "overlay"
	// or "look"); empty: an older BluFox, another scene, no links, or "look"
	// without a valid page. Set: the scene's pages draw the whole picture, so the
	// builder adds no background or text of its own.
	QString screen;
	QString screenUrl; // "look": the page that draws the screen (under everything)
};

struct LayoutVerticalScene {
	QString id;                        // game, chatting, ... or c-... for the streamer's own
	QString templateId;                // the plugin template ("gameplay"), empty for own scenes
	QVector<LayoutVerticalItem> items; // positions in the 1080 x 1920 frame
	QVector<VerticalCameraIn> cameras;
	QString layersUrl; // empty: none, or not a vertical layers page
	QString screenUrl; // the screen page of the 1080 x 1920 picture, or empty
	bool arranged = false;
};

struct Layout {
	int version = 0; // grows with every "Send to OBS"; 0: never sent
	QString sentAt;
	QString overlaysChangedAt;
	bool links = false; // the server handed out links at all
	QVector<LayoutOverlay> overlays;
	// The scenes (absent from servers before the overlay pack: none).
	QVector<LayoutScene> scenes;
	// The vertical picture (absent from older servers: off, no scenes).
	bool verticalOn = false;
	QVector<LayoutVerticalScene> verticalScenes;
};

// False for anything that is not a layout object. Unknown fields are ignored,
// overlays with an unknown kind or a bad id are dropped, names are cut and
// cleaned, and a link that fails isLiveOverlayUrl() is dropped (the overlay
// stays, without a link).
bool parseLayout(const QByteArray &json, Layout &out);

// One scene as the scene plan takes it; null for the streamer's own scenes.
std::optional<SceneLayoutIn> sceneLayoutIn(const LayoutScene &scene);

// The scene of a template, or null.
const LayoutScene *findScene(const Layout &layout, SceneTemplate tpl);

// BluFox Live 3.1: the streamer deleted this template's scene in the Studio. True when the
// layout lists scenes (every BluFox that sends scenes sends all five it has) and none fills
// this template; false without scenes (an older BluFox, or no layout).
bool sceneDeletedInStudio(const Layout &layout, SceneTemplate tpl);

// The link of an overlay's page in a scene (empty: none).
QString sceneItemUrl(const Layout &layout, const QString &sceneId, const QString &overlayId);

// One scene's vertical picture as the vertical plan takes it.
VerticalSceneIn verticalSceneIn(const LayoutVerticalScene &scene);

// The vertical picture of a template's scene, or null.
const LayoutVerticalScene *findVerticalScene(const Layout &layout, SceneTemplate tpl);

// The overlays as the scene plan takes them.
std::vector<PlanOverlay> planOverlays(const Layout &layout);

// The overlay with this id, or null.
const LayoutOverlay *findOverlay(const Layout &layout, const QString &id);

} // namespace blufox
