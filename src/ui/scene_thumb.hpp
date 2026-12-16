// SPDX-License-Identifier: GPL-2.0-or-later
// Scene thumbnails for "Build my scenes", drawn from the same plan the
// builder uses (core/scene_plan), so each picture is the real layout in small.
#pragma once

#include "../core/scene_plan.hpp"

#include <QPainter>
#include <QPixmap>
#include <QRectF>

namespace blufox {

struct ThumbOptions {
	bool sample = false; // draw an alert card too (the big preview)
	QString alertText;   // its line, e.g. "lanternfly is raiding"
	QString alertSub;
};

void paintScenePlan(QPainter &p, const QRectF &target, const ScenePlan &plan, const ThumbOptions &o = ThumbOptions());

// A rounded thumbnail at 'width' logical pixels (16:9).
QPixmap scenePixmap(const ScenePlan &plan, int width, qreal dpr, const ThumbOptions &o = ThumbOptions());

// The plan of one template with every kind of overlay (the template tiles:
// what the scene looks like with BluFox's overlays in it).
ScenePlan samplePlan(SceneTemplate t, bool camera = true, GameMode game = GameMode::AnyFullscreen);

} // namespace blufox
