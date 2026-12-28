// SPDX-License-Identifier: GPL-2.0-or-later
#include "vertical_plan.hpp"

#include <algorithm>
#include <cmath>

namespace blufox {

VerticalScenePlan planVerticalScene(const VerticalSceneIn &in, const std::vector<PlanOverlay> &overlays, bool hasGame)
{
	VerticalScenePlan plan;
	if (!in.tpl)
		return plan;
	plan.tpl = *in.tpl;
	const Rect frame{0, 0, kVerticalWidth, kVerticalHeight};
	if (in.hasScreenPage) {
		VerticalPart sp;
		sp.key = "screen";
		sp.role = VerticalRole::Screen;
		sp.rect = frame;
		plan.parts.push_back(sp);
	}
	if (hasGame && *in.tpl == SceneTemplate::Gameplay) {
		VerticalPart g;
		g.key = "game";
		g.role = VerticalRole::Game;
		g.rect = frame;
		plan.parts.push_back(g);
	}
	for (size_t i = 0; i < in.cameras.size() && i < 2; ++i) {
		const VerticalCameraIn &c = in.cameras[i];
		if (c.rect.empty())
			continue;
		VerticalPart p;
		p.key = "camera:" + std::to_string(i);
		p.role = VerticalRole::Camera;
		p.rect = c.rect;
		p.camera = int(i);
		p.hasCrop = c.hasCrop;
		p.crop = c.crop;
		plan.parts.push_back(p);
	}
	std::vector<VerticalItemIn> items = in.items;
	std::stable_sort(items.begin(), items.end(),
			 [](const VerticalItemIn &a, const VerticalItemIn &b) { return a.z < b.z; });
	for (const VerticalItemIn &item : items) {
		if (!item.hasUrl)
			continue;
		const auto o = std::find_if(overlays.begin(), overlays.end(),
					    [&](const PlanOverlay &x) { return x.id == item.overlayId; });
		if (o == overlays.end() || !o->enabled || !o->hasUrl || o->combinedChat)
			continue;
		const std::string key = "overlay:" + item.overlayId;
		if (std::any_of(plan.parts.begin(), plan.parts.end(),
				[&](const VerticalPart &p) { return p.key == key; }))
			continue;
		VerticalPart p;
		p.key = key;
		p.role = VerticalRole::Overlay;
		p.rect = frame;
		p.overlayId = item.overlayId;
		p.hidden = item.hidden;
		plan.parts.push_back(p);
	}
	if (in.hasLayers) {
		VerticalPart l;
		l.key = "layers";
		l.role = VerticalRole::Layers;
		l.rect = frame;
		plan.parts.push_back(l);
	}
	return plan;
}

} // namespace blufox
