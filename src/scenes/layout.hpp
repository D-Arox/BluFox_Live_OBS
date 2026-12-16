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

struct Layout {
	int version = 0; // grows with every "Send to OBS"; 0: never sent
	QString sentAt;
	QString overlaysChangedAt;
	bool links = false; // the server handed out links at all
	QVector<LayoutOverlay> overlays;
};

// False for anything that is not a layout object. Unknown fields are ignored,
// overlays with an unknown kind or a bad id are dropped, names are cut and
// cleaned, and a link that fails isLiveOverlayUrl() is dropped (the overlay
// stays, without a link).
bool parseLayout(const QByteArray &json, Layout &out);

// The overlays as the scene plan takes them.
std::vector<PlanOverlay> planOverlays(const Layout &layout);

// The overlay with this id, or null.
const LayoutOverlay *findOverlay(const Layout &layout, const QString &id);

} // namespace blufox
