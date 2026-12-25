// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_plan.hpp"

#include <algorithm>
#include <cmath>

namespace blufox {

namespace {

// Colours of the scenes the builder makes (the boards' thumbnails).
constexpr uint32_t kSceneBackground = 0x141a2c;
constexpr uint32_t kChatBackground = 0x1b2236;
constexpr uint32_t kEndingBackground = 0x161b2e;
constexpr uint32_t kTitleColor = 0xffffff;
constexpr uint32_t kSubtitleColor = 0xffb08f;
constexpr uint32_t kQuietSubtitle = 0xcfd7e6;

// The chat overlay page's column (live.css .lvo-chat): right 48, top 64,
// bottom 64, 470 wide; lines sit at the bottom and grow upwards.
constexpr double kChatLeft = 1920 - 48 - 470;
constexpr double kChatWidth = 470;
constexpr double kChatTop = 64;
constexpr double kChatBottom = 1080 - 64;

// Gameplay: the camera sits under the chat, in the chat's column.
constexpr double kGameplayCamGap = 32;
constexpr double kGameplayCamHeight = kChatWidth * 9.0 / 16.0; // 264.375
constexpr double kGameplayChatEnd = kChatBottom - kGameplayCamHeight - kGameplayCamGap;

PlannedPart background(uint32_t color)
{
	PlannedPart p;
	p.key = "background";
	p.role = PartRole::Background;
	p.fit = Fit::Stretch;
	p.rect = {0, 0, kRefWidth, kRefHeight};
	p.color = color;
	return p;
}

PlannedPart text(PartRole role, const std::string &key, const std::string &textKey, double y, double h, int size,
		 uint32_t color, double width = kRefWidth)
{
	PlannedPart p;
	p.key = key;
	p.role = role;
	p.fit = Fit::Shrink;
	p.rect = {(kRefWidth - width) / 2.0, y, width, h};
	p.textKey = textKey;
	p.textSize = size;
	p.color = color;
	return p;
}

PlannedPart overlayPart(const PlanOverlay &o)
{
	PlannedPart p;
	p.key = std::string("overlay:") + overlayKindId(o.kind);
	p.role = PartRole::Overlay;
	p.fit = Fit::Stretch;
	p.rect = {0, 0, kRefWidth, kRefHeight};
	p.overlay = o.kind;
	p.overlayId = o.id;
	return p;
}

std::string titleKey(SceneTemplate t)
{
	return std::string("Scenes.Title.") + templateId(t);
}

std::string subtitleKey(SceneTemplate t)
{
	return std::string("Scenes.Subtitle.") + templateId(t);
}

void addOverlay(ScenePlan &scene, const std::vector<PlanOverlay> &all, OverlayKind kind, std::vector<std::string> &used)
{
	const PlanOverlay *o = pickOverlay(all, kind);
	if (!o)
		return;
	scene.parts.push_back(overlayPart(*o));
	if (std::find(used.begin(), used.end(), o->id) == used.end())
		used.push_back(o->id);
}

} // namespace

const char *templateId(SceneTemplate t)
{
	switch (t) {
	case SceneTemplate::StartingSoon:
		return "starting-soon";
	case SceneTemplate::Gameplay:
		return "gameplay";
	case SceneTemplate::JustChatting:
		return "just-chatting";
	case SceneTemplate::BeRightBack:
		return "be-right-back";
	case SceneTemplate::Ending:
		return "ending";
	}
	return "gameplay";
}

std::optional<SceneTemplate> parseTemplateId(std::string_view id)
{
	for (SceneTemplate t : kAllTemplates)
		if (id == templateId(t))
			return t;
	return std::nullopt;
}

const char *overlayKindId(OverlayKind k)
{
	switch (k) {
	case OverlayKind::Alerts:
		return "alerts";
	case OverlayKind::Goal:
		return "goal";
	case OverlayKind::Chat:
		return "chat";
	case OverlayKind::Events:
		return "events";
	case OverlayKind::Leaderboard:
		return "leaderboard";
	case OverlayKind::Other:
		return "other";
	}
	return "alerts";
}

std::optional<OverlayKind> parseOverlayKind(std::string_view id)
{
	for (OverlayKind k :
	     {OverlayKind::Alerts, OverlayKind::Goal, OverlayKind::Chat, OverlayKind::Events, OverlayKind::Leaderboard})
		if (id == overlayKindId(k))
			return k;
	return std::nullopt;
}

std::string templateNameKey(SceneTemplate t)
{
	return std::string("Scenes.Template.") + templateId(t);
}

const PlanOverlay *pickOverlay(const std::vector<PlanOverlay> &overlays, OverlayKind kind)
{
	for (const PlanOverlay &o : overlays) {
		if (o.kind != kind || !o.enabled || !o.hasUrl || o.id.empty())
			continue;
		if (o.kind == OverlayKind::Chat && o.combinedChat)
			continue;
		return &o;
	}
	return nullptr;
}

Rect overlayContentRect(OverlayKind kind)
{
	switch (kind) {
	case OverlayKind::Alerts:
		return {470, 110, 980, 170}; // centred card, top 110 (live.css .lvo-alert-wrap)
	case OverlayKind::Goal:
		return {56, 900, 650, 126}; // left 56, bottom 54
	case OverlayKind::Chat:
		return {kChatLeft, kChatTop, kChatWidth, kChatBottom - kChatTop};
	case OverlayKind::Events:
		return {48, 64, 360, 300};
	case OverlayKind::Leaderboard:
		return {1920 - 64 - 560, 72, 560, 420};
	case OverlayKind::Other:
		return {};
	}
	return {};
}

Rect placedRect(const PlannedPart &part, const Rect &sourceRect, double sourceWidth, double sourceHeight)
{
	const double visW = sourceWidth - part.crop.left - part.crop.right;
	const double visH = sourceHeight - part.crop.top - part.crop.bottom;
	if (visW <= 0 || visH <= 0 || part.rect.empty())
		return {};
	// the source rectangle inside what the crop leaves
	const double x0 = std::max(sourceRect.x, double(part.crop.left));
	const double y0 = std::max(sourceRect.y, double(part.crop.top));
	const double x1 = std::min(sourceRect.right(), sourceWidth - part.crop.right);
	const double y1 = std::min(sourceRect.bottom(), sourceHeight - part.crop.bottom);
	if (x1 <= x0 || y1 <= y0)
		return {};
	const double sx = part.rect.w / visW;
	const double sy = part.rect.h / visH;
	return {part.rect.x + (x0 - part.crop.left) * sx, part.rect.y + (y0 - part.crop.top) * sy, (x1 - x0) * sx,
		(y1 - y0) * sy};
}

Rect visibleRect(const PlannedPart &part)
{
	if (part.role != PartRole::Overlay)
		return part.rect;
	return placedRect(part, {0, 0, kRefWidth, kRefHeight});
}

ScenePlan planLayoutScene(const SceneLayoutIn &layout, const PlanInput &in, std::vector<std::string> &used,
			  bool &skippedCombined)
{
	// the template's own background, game and text (the Studio's stand-in picture is not on stream)
	PlanInput base = in;
	base.templates = {layout.tpl};
	base.overlays.clear();
	base.camera = false;
	base.scenes.clear();
	const PlanResult r = planScenes(base);
	ScenePlan scene;
	scene.tpl = layout.tpl;
	if (!r.scenes.empty())
		scene.parts = r.scenes.front().parts;
	if (layout.screenDrawn) {
		// BluFox draws Starting soon / BRB / Ending in the channel's look, as the
		// Studio shows it: the builder's plain background and system-font text
		// would only show through (or before the pages load)
		scene.parts.erase(std::remove_if(scene.parts.begin(), scene.parts.end(),
						 [](const PlannedPart &p) {
							 return p.role == PartRole::Background ||
								p.role == PartRole::Title ||
								p.role == PartRole::Subtitle;
						 }),
				  scene.parts.end());
		if (layout.hasScreenPage) {
			PlannedPart p;
			p.key = "screen";
			p.role = PartRole::Screen;
			p.fit = Fit::Stretch;
			p.rect = {0, 0, kRefWidth, kRefHeight};
			p.sceneId = layout.id;
			scene.parts.insert(scene.parts.begin(), p);
		}
	}
	// the camera boxes, under every overlay (the Studio draws its camera stand-ins first)
	if (in.camera) {
		for (size_t i = 0; i < layout.cameras.size() && i < 2; ++i) {
			const CameraBoxIn &c = layout.cameras[i];
			if (c.rect.empty())
				continue;
			PlannedPart p;
			// the first keeps the key the templates used, so an earlier build's camera moves
			p.key = i == 0 ? std::string("camera") : "camera:" + std::to_string(i);
			p.role = PartRole::Camera;
			p.fit = Fit::Cover;
			p.rect = c.rect;
			p.camera = int(i);
			p.hasCover = c.hasCrop;
			p.cover = c.crop;
			scene.parts.push_back(p);
		}
	}
	std::vector<SceneItemIn> items = layout.items;
	std::stable_sort(items.begin(), items.end(),
			 [](const SceneItemIn &a, const SceneItemIn &b) { return a.z < b.z; });
	for (const SceneItemIn &item : items) {
		const auto o = std::find_if(in.overlays.begin(), in.overlays.end(),
					    [&](const PlanOverlay &x) { return x.id == item.overlayId; });
		if (o == in.overlays.end() || !o->enabled || !item.hasUrl || item.overlayId.empty())
			continue;
		if (o->combinedChat) {
			skippedCombined = true;
			continue;
		}
		const std::string key = "overlay:" + item.overlayId;
		if (std::any_of(scene.parts.begin(), scene.parts.end(),
				[&](const PlannedPart &p) { return p.key == key; }))
			continue;
		// the page draws the box (position, size, rotation, opacity): the source fills the frame
		PlannedPart p;
		p.key = key;
		p.role = PartRole::Overlay;
		p.fit = Fit::Stretch;
		p.rect = {0, 0, kRefWidth, kRefHeight};
		p.overlay = o->kind;
		p.overlayId = item.overlayId;
		p.sceneId = layout.id;
		p.hidden = item.hidden;
		p.box = item.box;
		scene.parts.push_back(p);
		if (std::find(used.begin(), used.end(), item.overlayId) == used.end())
			used.push_back(item.overlayId);
	}
	if (layout.hasLayers) {
		PlannedPart p;
		p.key = "layers";
		p.role = PartRole::Layers;
		p.fit = Fit::Stretch;
		p.rect = {0, 0, kRefWidth, kRefHeight};
		p.sceneId = layout.id;
		scene.parts.push_back(p);
	}
	return scene;
}

PlanResult planScenes(const PlanInput &in)
{
	PlanResult result;
	std::vector<std::string> used;
	const bool game = in.game != GameMode::None;
	for (SceneTemplate t : kAllTemplates) {
		if (std::find(in.templates.begin(), in.templates.end(), t) == in.templates.end())
			continue;
		// the scene as BluFox's Studio arranged it, when BluFox sent it
		const auto arranged = std::find_if(in.scenes.begin(), in.scenes.end(),
						   [t](const SceneLayoutIn &s) { return s.tpl == t; });
		if (arranged != in.scenes.end()) {
			result.scenes.push_back(planLayoutScene(*arranged, in, used, result.skippedCombinedChat));
			continue;
		}
		ScenePlan scene;
		scene.tpl = t;
		switch (t) {
		case SceneTemplate::StartingSoon:
			scene.parts.push_back(background(kSceneBackground));
			scene.parts.push_back(
				text(PartRole::Title, "title", titleKey(t), 400, 170, 112, kTitleColor, 1300));
			scene.parts.push_back(text(PartRole::Subtitle, "subtitle", subtitleKey(t), 580, 80, 44,
						   kSubtitleColor, 1300));
			addOverlay(scene, in.overlays, OverlayKind::Chat, used);
			addOverlay(scene, in.overlays, OverlayKind::Alerts, used);
			break;
		case SceneTemplate::Gameplay: {
			if (game) {
				PlannedPart g;
				g.key = "game";
				g.role = PartRole::Game;
				g.fit = Fit::Contain;
				g.rect = {0, 0, kRefWidth, kRefHeight};
				scene.parts.push_back(g);
			} else {
				scene.parts.push_back(background(kSceneBackground));
			}
			if (in.camera) {
				PlannedPart c;
				c.key = "camera";
				c.role = PartRole::Camera;
				c.fit = Fit::Contain;
				c.rect = {kChatLeft, kChatBottom - kGameplayCamHeight, kChatWidth, kGameplayCamHeight};
				scene.parts.push_back(c);
			}
			addOverlay(scene, in.overlays, OverlayKind::Goal, used);
			if (const PlanOverlay *chat = pickOverlay(in.overlays, OverlayKind::Chat)) {
				PlannedPart p = overlayPart(*chat);
				if (in.camera) {
					// Lines end above the camera: cut the page's top so its
					// bottom (where the newest line is) moves up, and put
					// what is left where the column's top was.
					const int cut = int(kChatBottom - kGameplayChatEnd) + int(kChatTop);
					p.crop.top = cut;
					p.rect = {0, kChatTop, kRefWidth, kRefHeight - cut};
				}
				scene.parts.push_back(p);
				if (std::find(used.begin(), used.end(), chat->id) == used.end())
					used.push_back(chat->id);
			}
			addOverlay(scene, in.overlays, OverlayKind::Alerts, used);
			break;
		}
		case SceneTemplate::JustChatting:
			scene.parts.push_back(background(kChatBackground));
			if (in.camera) {
				PlannedPart c;
				c.key = "camera";
				c.role = PartRole::Camera;
				c.fit = Fit::Contain;
				c.rect = {64, 140, 1280, 720};
				scene.parts.push_back(c);
			}
			addOverlay(scene, in.overlays, OverlayKind::Goal, used);
			addOverlay(scene, in.overlays, OverlayKind::Chat, used);
			addOverlay(scene, in.overlays, OverlayKind::Alerts, used);
			break;
		case SceneTemplate::BeRightBack:
			scene.parts.push_back(background(kSceneBackground));
			scene.parts.push_back(
				text(PartRole::Title, "title", titleKey(t), 420, 160, 104, kTitleColor, 1300));
			scene.parts.push_back(text(PartRole::Subtitle, "subtitle", subtitleKey(t), 590, 70, 40,
						   kQuietSubtitle, 1300));
			addOverlay(scene, in.overlays, OverlayKind::Events, used);
			addOverlay(scene, in.overlays, OverlayKind::Chat, used);
			addOverlay(scene, in.overlays, OverlayKind::Alerts, used);
			break;
		case SceneTemplate::Ending:
			scene.parts.push_back(background(kEndingBackground));
			// below the event list and the leaderboard, which sit at the top
			scene.parts.push_back(
				text(PartRole::Title, "title", titleKey(t), 560, 150, 100, kTitleColor, 1200));
			scene.parts.push_back(text(PartRole::Subtitle, "subtitle", subtitleKey(t), 720, 70, 40,
						   kQuietSubtitle, 1200));
			addOverlay(scene, in.overlays, OverlayKind::Events, used);
			addOverlay(scene, in.overlays, OverlayKind::Leaderboard, used);
			addOverlay(scene, in.overlays, OverlayKind::Alerts, used);
			break;
		}
		result.scenes.push_back(std::move(scene));
	}
	// the templates leave every chat with YouTube chat out (the Studio's scenes say so above, only where it is placed)
	if (in.scenes.empty())
		for (const PlanOverlay &o : in.overlays)
			if (o.kind == OverlayKind::Chat && o.combinedChat && o.enabled && o.hasUrl)
				result.skippedCombinedChat = true;
	result.overlaysUsed = int(used.size());
	return result;
}

LayoutError layoutError(int status, bool parsed, std::string_view errorCode)
{
	if (status == 200)
		return parsed ? LayoutError::None : LayoutError::Unreachable;
	if (status == 401)
		return LayoutError::NeedsReconnect;
	if (status == 403)
		return errorCode == "insufficient_scope" ? LayoutError::NeedsReconnect : LayoutError::NotAllowed;
	if (status == 404)
		return LayoutError::NotOnServer;
	return LayoutError::Unreachable;
}

Crop coverCrop(double sw, double sh, const Rect &box, bool hasCrop, const CropPercent &crop)
{
	Crop out;
	if (sw <= 0 || sh <= 0 || box.empty())
		return out;
	double left, top, w, h;
	if (hasCrop) {
		w = std::clamp(crop.w, 1.0, 100.0) / 100.0 * sw;
		h = std::clamp(crop.h, 1.0, 100.0) / 100.0 * sh;
		left = std::clamp(crop.x, 0.0, 100.0) / 100.0 * sw;
		top = std::clamp(crop.y, 0.0, 100.0) / 100.0 * sh;
		left = std::min(left, sw - w);
		top = std::min(top, sh - h);
	} else {
		const double aspect = box.w / box.h;
		if (sw / sh > aspect) {
			h = sh;
			w = sh * aspect;
		} else {
			w = sw;
			h = sw / aspect;
		}
		left = (sw - w) / 2;
		top = (sh - h) / 2;
	}
	out.left = int(std::lround(left));
	out.top = int(std::lround(top));
	out.right = std::max(0, int(std::lround(sw - left - w)));
	out.bottom = std::max(0, int(std::lround(sh - top - h)));
	return out;
}

} // namespace blufox
