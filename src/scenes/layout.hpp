// SPDX-License-Identifier: GPL-2.0-or-later
// The layout from BluFox (GET /obs/layout, docs/API.md): the channel's BluFox
// Live overlays with their private links, and the version of the web's last
// "Send to OBS". Parsed strictly: anything unexpected is dropped, and a link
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

#include <vector>

namespace blufox {

constexpr int kLayoutMaxOverlays = 50;

struct LayoutOverlay {
	QString id;
	OverlayKind kind = OverlayKind::Alerts;
	QString name;
	bool enabled = true;
	QString url; // empty: no link (not allowed, or not a valid overlay page)
	bool combinedChat = false;
};

// The vertical picture of one scene (BluFox: scenes[].vertical). Positions in
// the 1080 x 1920 frame.
struct LayoutVerticalItem {
	QString overlayId;
	QString url; // empty: no link, or not a vertical overlay page
	bool hidden = false;
	int z = 0;
};

struct LayoutVerticalScene {
	QString id;         // game, chatting, ... or c-... for the streamer's own
	QString templateId; // the plugin template ("gameplay"), empty for own scenes
	QVector<LayoutVerticalItem> items;
	QVector<VerticalCameraIn> cameras;
	QString layersUrl; // empty: none, or not a vertical layers page
	bool arranged = false;
};

struct Layout {
	int version = 0; // grows with every "Send to OBS"; 0: never sent
	QString sentAt;
	QString overlaysChangedAt;
	bool links = false; // the server handed out links at all
	QVector<LayoutOverlay> overlays;
	// The vertical picture (absent from older servers: off, no scenes).
	bool verticalOn = false;
	QVector<LayoutVerticalScene> verticalScenes;
};

// False for anything that is not a layout object. Unknown fields are ignored,
// overlays with an unknown kind or a bad id are dropped, names are cut and
// cleaned, and a link that fails isLiveOverlayUrl() is dropped (the overlay
// stays, without a link).
bool parseLayout(const QByteArray &json, Layout &out);

// One scene's vertical picture as the vertical plan takes it.
VerticalSceneIn verticalSceneIn(const LayoutVerticalScene &scene);

// The vertical picture of a template's scene, or null.
const LayoutVerticalScene *findVerticalScene(const Layout &layout, SceneTemplate tpl);

// The overlays as the scene plan takes them.
std::vector<PlanOverlay> planOverlays(const Layout &layout);

// The overlay with this id, or null.
const LayoutOverlay *findOverlay(const Layout &layout, const QString &id);

} // namespace blufox
