// SPDX-License-Identifier: GPL-2.0-or-later
// "Build my scenes": template -> scenes, parts and where they go.
#include "check.hpp"

#include "scene_plan.hpp"

#include <algorithm>
#include <cmath>
#include <string>

using namespace blufox;

namespace {

PlanOverlay overlay(const char *id, OverlayKind kind, bool combined = false)
{
	PlanOverlay o;
	o.id = id;
	o.kind = kind;
	o.hasUrl = true;
	o.combinedChat = combined;
	return o;
}

const PlannedPart *part(const ScenePlan &s, const std::string &key)
{
	for (const PlannedPart &p : s.parts)
		if (p.key == key)
			return &p;
	return nullptr;
}

int indexOf(const ScenePlan &s, const std::string &key)
{
	for (size_t i = 0; i < s.parts.size(); ++i)
		if (s.parts[i].key == key)
			return int(i);
	return -1;
}

bool overlaps(const Rect &a, const Rect &b)
{
	return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

bool inside(const Rect &r)
{
	return r.x >= 0 && r.y >= 0 && r.right() <= kRefWidth + 0.001 && r.bottom() <= kRefHeight + 0.001;
}

PlanInput everything()
{
	PlanInput in;
	in.templates.assign(std::begin(kAllTemplates), std::end(kAllTemplates));
	in.camera = true;
	in.game = GameMode::AnyFullscreen;
	in.overlays = {overlay("a1", OverlayKind::Alerts), overlay("c1", OverlayKind::Chat),
		       overlay("g1", OverlayKind::Goal), overlay("e1", OverlayKind::Events),
		       overlay("l1", OverlayKind::Leaderboard)};
	return in;
}

void testIds()
{
	for (SceneTemplate t : kAllTemplates) {
		CHECK(parseTemplateId(templateId(t)) == t);
		CHECK(templateNameKey(t) == std::string("Scenes.Template.") + templateId(t));
	}
	CHECK(!parseTemplateId("Gameplay"));
	CHECK(!parseTemplateId(""));
	CHECK(parseOverlayKind("chat") == OverlayKind::Chat);
	CHECK(!parseOverlayKind("chats"));
}

void testAllFiveInOrder()
{
	PlanInput in = everything();
	// asked for in any order: built in the board's order
	std::reverse(in.templates.begin(), in.templates.end());
	const PlanResult r = planScenes(in);
	CHECK_EQ(r.scenes.size(), size_t(5));
	for (size_t i = 0; i < r.scenes.size() && i < 5; ++i)
		CHECK(r.scenes[i].tpl == kAllTemplates[i]);
	CHECK_EQ(r.overlaysUsed, 5);
	CHECK(!r.skippedCombinedChat);
	for (const ScenePlan &s : r.scenes) {
		// keys are unique within a scene, every part is on the canvas
		for (size_t i = 0; i < s.parts.size(); ++i) {
			CHECK(inside(s.parts[i].rect));
			CHECK(!visibleRect(s.parts[i]).empty());
			for (size_t j = i + 1; j < s.parts.size(); ++j)
				CHECK(s.parts[i].key != s.parts[j].key);
		}
		// alerts always on top of everything
		CHECK(part(s, "overlay:alerts") != nullptr);
		CHECK_EQ(indexOf(s, "overlay:alerts"), int(s.parts.size()) - 1);
	}
}

void testOnlyPicked()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::Ending, SceneTemplate::Gameplay};
	const PlanResult r = planScenes(in);
	CHECK_EQ(r.scenes.size(), size_t(2));
	CHECK(r.scenes[0].tpl == SceneTemplate::Gameplay);
	CHECK(r.scenes[1].tpl == SceneTemplate::Ending);
	in.templates.clear();
	CHECK(planScenes(in).scenes.empty());
}

void testGameplay()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::Gameplay};
	const ScenePlan s = planScenes(in).scenes.at(0);
	const PlannedPart *game = part(s, "game");
	const PlannedPart *cam = part(s, "camera");
	const PlannedPart *chat = part(s, "overlay:chat");
	CHECK(game && cam && chat && part(s, "overlay:goal"));
	CHECK(!part(s, "overlay:leaderboard"));
	if (!game || !cam || !chat)
		return;
	// game fills the canvas, under everything
	CHECK_EQ(indexOf(s, "game"), 0);
	CHECK(game->fit == Fit::Contain);
	CHECK(game->rect.w == kRefWidth && game->rect.h == kRefHeight);
	// the camera is 16:9, in the chat's column, at the bottom margin
	CHECK(cam->fit == Fit::Contain);
	CHECK(std::fabs(cam->rect.w / cam->rect.h - 16.0 / 9.0) < 0.01);
	CHECK(std::fabs(cam->rect.bottom() - 1016) < 0.5);
	const Rect column = overlayContentRect(OverlayKind::Chat);
	CHECK(std::fabs(cam->rect.x - column.x) < 0.5 && std::fabs(cam->rect.w - column.w) < 0.5);
	// the chat page is cut so its lines end above the camera, at the same size
	CHECK(chat->crop.top > 0 && chat->crop.left == 0 && chat->crop.right == 0 && chat->crop.bottom == 0);
	CHECK(std::fabs(chat->rect.w - kRefWidth) < 0.001);
	CHECK(std::fabs(chat->rect.h - (kRefHeight - chat->crop.top)) < 0.001); // 1:1, not squeezed
	const Rect lines = placedRect(*chat, column);
	CHECK(!lines.empty());
	CHECK(!overlaps(lines, cam->rect));
	CHECK(lines.bottom() <= cam->rect.y - 24);
	CHECK(std::fabs(lines.y - 64) < 0.5); // the column still starts at the top margin
	CHECK(std::fabs(lines.x - column.x) < 0.001 && std::fabs(lines.w - column.w) < 0.001);
	// the camera is drawn above the game and the goal, the chat above the camera
	CHECK(indexOf(s, "camera") > indexOf(s, "game"));
	CHECK(indexOf(s, "overlay:chat") > indexOf(s, "camera"));
}

void testGameplayWithoutCameraOrGame()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::Gameplay};
	in.camera = false;
	in.game = GameMode::None;
	const ScenePlan s = planScenes(in).scenes.at(0);
	CHECK(!part(s, "camera"));
	CHECK(!part(s, "game"));
	CHECK(part(s, "background") != nullptr);
	// no camera: the chat page is whole again
	const PlannedPart *chat = part(s, "overlay:chat");
	CHECK(chat && chat->crop.none() && chat->rect.y == 0 && chat->rect.h == kRefHeight);
}

void testJustChatting()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::JustChatting};
	const ScenePlan s = planScenes(in).scenes.at(0);
	const PlannedPart *cam = part(s, "camera");
	CHECK(cam != nullptr);
	CHECK(!part(s, "game")); // no game in Just chatting, even with one picked
	if (!cam)
		return;
	CHECK(std::fabs(cam->rect.w / cam->rect.h - 16.0 / 9.0) < 0.01);
	CHECK(!overlaps(cam->rect, overlayContentRect(OverlayKind::Chat)));
	CHECK(!overlaps(cam->rect, overlayContentRect(OverlayKind::Goal)));
}

void testTextScenes()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::StartingSoon, SceneTemplate::BeRightBack, SceneTemplate::Ending};
	const PlanResult r = planScenes(in);
	for (const ScenePlan &s : r.scenes) {
		const PlannedPart *title = part(s, "title");
		const PlannedPart *sub = part(s, "subtitle");
		CHECK(title && sub);
		if (!title || !sub)
			continue;
		CHECK(title->role == PartRole::Title && title->fit == Fit::Shrink);
		CHECK(title->textKey == std::string("Scenes.Title.") + templateId(s.tpl));
		CHECK(sub->textKey == std::string("Scenes.Subtitle.") + templateId(s.tpl));
		CHECK(title->textSize > sub->textSize);
		CHECK(title->rect.bottom() <= sub->rect.y);
		// centred
		CHECK(std::fabs(title->rect.x + title->rect.w / 2 - kRefWidth / 2) < 0.5);
		CHECK(!part(s, "camera") && !part(s, "game"));
		CHECK_EQ(indexOf(s, "background"), 0);
	}
	// the ending's text stays clear of the event list and the leaderboard at the top
	const ScenePlan &ending = r.scenes.at(2);
	CHECK(ending.tpl == SceneTemplate::Ending);
	const PlannedPart *title = part(ending, "title");
	CHECK(part(ending, "overlay:leaderboard") && part(ending, "overlay:events"));
	if (title) {
		CHECK(!overlaps(title->rect, overlayContentRect(OverlayKind::Leaderboard)));
		CHECK(!overlaps(title->rect, overlayContentRect(OverlayKind::Events)));
	}
}

void testOverlayChoice()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::Gameplay};
	// switched off, without a link, or a second one of a kind: the first usable one
	in.overlays = {overlay("off", OverlayKind::Goal), overlay("nolink", OverlayKind::Goal),
		       overlay("goal2", OverlayKind::Goal), overlay("goal3", OverlayKind::Goal)};
	in.overlays[0].enabled = false;
	in.overlays[1].hasUrl = false;
	const PlanResult r = planScenes(in);
	const PlannedPart *goal = part(r.scenes.at(0), "overlay:goal");
	CHECK(goal && goal->overlayId == "goal2");
	CHECK_EQ(r.overlaysUsed, 1);
	CHECK(pickOverlay(in.overlays, OverlayKind::Chat) == nullptr);

	// no overlays at all (no links): scenes with captures and text only
	in.overlays.clear();
	in.templates.assign(std::begin(kAllTemplates), std::end(kAllTemplates));
	const PlanResult bare = planScenes(in);
	CHECK_EQ(bare.scenes.size(), size_t(5));
	CHECK_EQ(bare.overlaysUsed, 0);
	for (const ScenePlan &s : bare.scenes)
		for (const PlannedPart &p : s.parts)
			CHECK(p.role != PartRole::Overlay);
}

void testCombinedChatNeverPlaced()
{
	PlanInput in = everything();
	in.overlays = {overlay("a1", OverlayKind::Alerts), overlay("mixed", OverlayKind::Chat, true)};
	const PlanResult r = planScenes(in);
	CHECK(r.skippedCombinedChat);
	for (const ScenePlan &s : r.scenes)
		CHECK(!part(s, "overlay:chat"));
	// a Twitch-only chat overlay next to it is used
	in.overlays.push_back(overlay("twitch-only", OverlayKind::Chat));
	const PlanResult r2 = planScenes(in);
	CHECK(r2.skippedCombinedChat);
	const PlannedPart *chat = part(r2.scenes.at(1), "overlay:chat");
	CHECK(chat && chat->overlayId == "twitch-only");
	// a switched-off combined chat is nothing to tell
	in.overlays = {overlay("mixed", OverlayKind::Chat, true)};
	in.overlays[0].enabled = false;
	CHECK(!planScenes(in).skippedCombinedChat);
}

void testPlacedRect()
{
	PlannedPart p;
	p.role = PartRole::Overlay;
	p.rect = {0, 0, kRefWidth, kRefHeight};
	const Rect same = placedRect(p, {100, 200, 300, 400});
	CHECK(same.x == 100 && same.y == 200 && same.w == 300 && same.h == 400);
	// cropped away entirely
	p.crop.top = 700;
	p.rect = {0, 0, kRefWidth, kRefHeight - 700};
	CHECK(placedRect(p, {0, 100, 100, 100}).empty());
	// half cut
	const Rect half = placedRect(p, {0, 650, 100, 100});
	CHECK(half.y == 0 && half.h == 50);
	// a crop that leaves nothing
	p.crop.top = 1080;
	CHECK(placedRect(p, {0, 0, 10, 10}).empty());
}

SceneLayoutIn arranged(SceneTemplate tpl, const char *id)
{
	SceneLayoutIn s;
	s.id = id;
	s.tpl = tpl;
	return s;
}

SceneItemIn item(const char *id, Rect box, int z, bool hidden = false)
{
	SceneItemIn i;
	i.overlayId = id;
	i.box = box;
	i.z = z;
	i.hidden = hidden;
	i.hasUrl = true;
	return i;
}

// The Studio's scene decides: its camera boxes, its overlays (and no others) bottom to top, hidden ones hidden,
// its layers page on top; the template keeps its background, game and text.
void testArrangedScene()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::Gameplay, SceneTemplate::StartingSoon, SceneTemplate::Ending};
	in.overlays.push_back(overlay("h1", OverlayKind::Other));
	in.overlays.push_back(overlay("y1", OverlayKind::Chat, true));
	SceneLayoutIn game = arranged(SceneTemplate::Gameplay, "game");
	game.items = {item("c1", {1400, 379, 472, 655}, 3),     item("g1", {1400, 280, 472, 70}, 1),
		      item("h1", {40, 560, 620, 170}, 2, true), item("a1", {410, 140, 1100, 400}, 0),
		      item("y1", {0, 0, 400, 400}, 4),          item("gone", {0, 0, 100, 100}, 5)};
	SceneItemIn noLink = item("e1", {48, 64, 560, 460}, 6);
	noLink.hasUrl = false;
	game.items.push_back(noLink);
	CameraBoxIn cam;
	cam.rect = {1400, 48, 472, 220};
	CameraBoxIn second;
	second.rect = {80, 80, 560, 315};
	second.hasCrop = true;
	second.crop = {10, 0, 60, 100};
	game.cameras = {cam, second};
	game.hasLayers = true;
	SceneLayoutIn starting = arranged(SceneTemplate::StartingSoon, "starting"); // nothing in it
	in.scenes = {game, starting};
	const PlanResult r = planScenes(in);
	CHECK_EQ(r.scenes.size(), size_t(3));
	if (r.scenes.size() != 3)
		return;
	const ScenePlan &s = r.scenes[1]; // the board's order: Starting soon, Gameplay, Ending
	CHECK(s.tpl == SceneTemplate::Gameplay);
	std::string keys;
	for (const PlannedPart &p : s.parts)
		keys += p.key + " ";
	CHECK_EQ(keys, std::string("game camera camera:1 overlay:a1 overlay:g1 overlay:h1 overlay:c1 layers "));
	const PlannedPart *c0 = part(s, "camera");
	const PlannedPart *c1 = part(s, "camera:1");
	CHECK(c0 && c0->fit == Fit::Cover && c0->rect.x == 1400 && c0->rect.y == 48 && c0->rect.h == 220);
	CHECK(c1 && c1->camera == 1 && c1->hasCover && c1->cover.x == 10);
	const PlannedPart *h = part(s, "overlay:h1");
	CHECK(h && h->hidden && h->overlay == OverlayKind::Other && h->sceneId == "game");
	const PlannedPart *chat = part(s, "overlay:c1");
	CHECK(chat && chat->rect.x == 0 && chat->rect.w == kRefWidth && chat->rect.h == kRefHeight &&
	      chat->crop.none());
	CHECK(chat && chat->rotation == 0 && !chat->hidden);
	CHECK(part(s, "layers") && part(s, "layers")->role == PartRole::Layers && part(s, "layers")->sceneId == "game");
	CHECK(r.skippedCombinedChat);
	// Starting soon: arranged empty in the Studio, so no template overlays; its title stays
	const ScenePlan &st = r.scenes[0];
	CHECK(part(st, "title") && part(st, "background"));
	CHECK(!part(st, "overlay:chat") && !part(st, "overlay:alerts") && !part(st, "overlay:c1"));
	// Ending: not sent, the template's own parts
	CHECK(part(r.scenes[2], "overlay:events") && part(r.scenes[2], "overlay:leaderboard"));
	CHECK_EQ(r.overlaysUsed, 6); // a1 g1 h1 c1 + e1 l1 of Ending
	// no camera chosen: no camera parts
	in.camera = false;
	const PlanResult nocam = planScenes(in);
	CHECK(!part(nocam.scenes[1], "camera") && !part(nocam.scenes[1], "camera:1"));
}

// BluFox draws Starting soon / BRB / Ending in the channel's look (scenes[].screen):
// no plain background or system-font text of the builder's, the screen page at the bottom
void testScreenDrawnByBluFox()
{
	PlanInput in = everything();
	in.templates = {SceneTemplate::StartingSoon, SceneTemplate::BeRightBack, SceneTemplate::Ending};
	in.overlays.push_back(overlay("s1", OverlayKind::Other));
	SceneLayoutIn starting = arranged(SceneTemplate::StartingSoon, "starting");
	starting.items = {item("a1", {410, 140, 1100, 400}, 0)};
	starting.screenDrawn = true;
	starting.hasScreenPage = true; // no screens overlay: the look's screen page
	SceneLayoutIn brb = arranged(SceneTemplate::BeRightBack, "brb");
	brb.items = {item("s1", {0, 0, 1920, 1080}, -1), item("c1", {1400, 300, 472, 600}, 0)};
	brb.screenDrawn = true;                                           // the channel's screen overlay under the rest
	SceneLayoutIn ending = arranged(SceneTemplate::Ending, "ending"); // an older BluFox: no screen field
	in.scenes = {starting, brb, ending};
	const PlanResult r = planScenes(in);
	CHECK_EQ(r.scenes.size(), size_t(3));
	if (r.scenes.size() != 3)
		return;
	std::string keys;
	for (const PlannedPart &p : r.scenes[0].parts)
		keys += p.key + " ";
	CHECK_EQ(keys, std::string("screen overlay:a1 "));
	const PlannedPart *sp = part(r.scenes[0], "screen");
	CHECK(sp && sp->role == PartRole::Screen && sp->sceneId == "starting" && sp->rect.w == kRefWidth &&
	      sp->rect.h == kRefHeight && sp->fit == Fit::Stretch && sp->crop.none());
	keys.clear();
	for (const PlannedPart &p : r.scenes[1].parts)
		keys += p.key + " ";
	CHECK_EQ(keys, std::string("overlay:s1 overlay:c1 "));
	// the older answer keeps the template's own background and texts
	CHECK(part(r.scenes[2], "background") && part(r.scenes[2], "title") && part(r.scenes[2], "subtitle"));
	CHECK(!part(r.scenes[2], "screen"));
}

} // namespace

int main()
{
	testIds();
	testScreenDrawnByBluFox();
	testAllFiveInOrder();
	testOnlyPicked();
	testGameplay();
	testGameplayWithoutCameraOrGame();
	testJustChatting();
	testTextScenes();
	testOverlayChoice();
	testCombinedChatNeverPlaced();
	testPlacedRect();
	testArrangedScene();
	// Why the overlays didn't load: each answer of GET /api/v1/obs/layout
	CHECK(layoutError(200, true, "") == LayoutError::None);
	CHECK(layoutError(200, false, "") == LayoutError::Unreachable); // not a layout
	CHECK(layoutError(404, false, "") == LayoutError::NotOnServer); // endpoint not deployed
	CHECK(layoutError(0, false, "") == LayoutError::Unreachable);   // no answer at all
	CHECK(layoutError(-1, false, "") == LayoutError::Unreachable);
	CHECK(layoutError(500, false, "") == LayoutError::Unreachable);
	CHECK(layoutError(502, false, "") == LayoutError::Unreachable);
	CHECK(layoutError(401, false, "") == LayoutError::NeedsReconnect);
	CHECK(layoutError(403, false, "insufficient_scope") == LayoutError::NeedsReconnect);
	CHECK(layoutError(403, false, "forbidden") == LayoutError::NotAllowed);
	CHECK(layoutError(403, false, "") == LayoutError::NotAllowed);

	TEST_MAIN_END();
}
