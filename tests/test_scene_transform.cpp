// SPDX-License-Identifier: GPL-2.0-or-later
// BluFox's layout -> OBS: where each part of a scene goes (scene item transforms).
#include "check.hpp"

#include "scene_plan.hpp"
#include "scene_transform.hpp"

#include <cmath>

using namespace blufox;

namespace {

bool near(double a, double b, double eps = 0.01)
{
	return std::fabs(a - b) <= eps;
}

// The corners of a box turned around its centre, clockwise from the top left
// (the Studio's live-scenes.ts liveRotatedCorners).
std::array<Point, 4> studioCorners(const Rect &r, double deg)
{
	const double cx = r.x + r.w / 2, cy = r.y + r.h / 2;
	const double a = deg * 3.14159265358979323846 / 180.0;
	const double sx[4] = {-1, 1, 1, -1}, sy[4] = {-1, -1, 1, 1};
	std::array<Point, 4> out;
	for (int i = 0; i < 4; ++i) {
		const double dx = sx[i] * r.w / 2, dy = sy[i] * r.h / 2;
		out[size_t(i)] = {cx + dx * std::cos(a) - dy * std::sin(a), cy + dx * std::sin(a) + dy * std::cos(a)};
	}
	return out;
}

PlanOverlay overlay(const char *id, OverlayKind kind)
{
	PlanOverlay o;
	o.id = id;
	o.kind = kind;
	o.hasUrl = true;
	return o;
}

// The owner's Gameplay scene: camera top right, the goal bar under it, the chat under that, alerts in the middle.
SceneLayoutIn ownersGameplay()
{
	SceneLayoutIn s;
	s.id = "game";
	s.tpl = SceneTemplate::Gameplay;
	auto item = [](const char *id, Rect box, int z) {
		SceneItemIn i;
		i.overlayId = id;
		i.box = box;
		i.z = z;
		i.hasUrl = true;
		return i;
	};
	s.items = {item("c1", {1400, 379, 472, 655}, 2), item("a1", {410, 140, 1100, 400}, 0),
		   item("g1", {1400, 280, 472, 70}, 1)};
	CameraBoxIn cam;
	cam.rect = {1400, 48, 472, 220};
	s.cameras = {cam};
	return s;
}

void testUnrotated()
{
	PlannedPart p;
	p.rect = {1400, 48, 472, 220};
	p.fit = Fit::Contain;
	const ItemTransform t = partTransform(p, 1920, 1080);
	CHECK(near(t.posX, 1400) && near(t.posY, 48));
	CHECK(near(t.boundsX, 472) && near(t.boundsY, 220));
	CHECK_EQ(t.rot, 0.0f);
	CHECK_EQ(t.alignment, kObsAlignLeft | kObsAlignTop);
	CHECK_EQ(t.boundsType, kObsBoundsScaleInner);
	CHECK_EQ(t.boundsAlignment, kObsAlignCenter);
	// a 2560 x 1440 canvas: the same place, scaled
	const ItemTransform big = partTransform(p, 2560, 1440);
	CHECK(near(big.posX, 1400 * 4.0 / 3) && near(big.posY, 64));
	CHECK(near(big.boundsX, 472 * 4.0 / 3) && near(big.boundsY, 220 * 4.0 / 3));
}

// A part turned by the Studio turns around the box's centre in OBS too.
void testRotation()
{
	for (double deg : {12.0, -30.0, 90.0, 180.0, 233.5}) {
		PlannedPart p;
		p.rect = {1400, 379, 472, 655};
		p.rotation = deg;
		p.fit = Fit::Stretch;
		const ItemTransform t = partTransform(p, 1920, 1080);
		CHECK(near(t.rot, deg));
		const auto obs = transformCorners(t);
		const auto studio = studioCorners(p.rect, deg);
		for (size_t i = 0; i < 4; ++i)
			CHECK(near(obs[i].x, studio[i].x) && near(obs[i].y, studio[i].y));
		// the centre stays where it is
		const double cx = (obs[0].x + obs[2].x) / 2, cy = (obs[0].y + obs[2].y) / 2;
		CHECK(near(cx, 1400 + 236) && near(cy, 379 + 327.5));
	}
	// on another canvas size as well
	PlannedPart p;
	p.rect = {100, 200, 500, 600};
	p.rotation = 20;
	const ItemTransform t = partTransform(p, 1280, 720);
	const auto obs = transformCorners(t);
	const Rect scaled{100 * 2.0 / 3, 200 * 2.0 / 3, 500 * 2.0 / 3, 600 * 2.0 / 3};
	const auto studio = studioCorners(scaled, 20);
	for (size_t i = 0; i < 4; ++i)
		CHECK(near(obs[i].x, studio[i].x) && near(obs[i].y, studio[i].y));
}

// A camera box fills with the middle of the camera's picture, cropped to the box's shape.
void testCameraCover()
{
	PlannedPart p;
	p.role = PartRole::Camera;
	p.fit = Fit::Cover;
	p.rect = {1400, 48, 472, 220};
	// 1920 x 1080 camera into a 472 x 220 box: keep 1920 x 895, cut 92 / 93 off top and bottom
	const ItemTransform t = partTransform(p, 1920, 1080, 1920, 1080);
	CHECK_EQ(t.boundsType, kObsBoundsStretch);
	CHECK(near(t.boundsX, 472) && near(t.boundsY, 220));
	CHECK_EQ(t.cropLeft, 0);
	CHECK_EQ(t.cropRight, 0);
	CHECK(t.cropTop + t.cropBottom == 1080 - 895 || t.cropTop + t.cropBottom == 1080 - 894);
	const double keptAspect = 1920.0 / double(1080 - t.cropTop - t.cropBottom);
	CHECK(near(keptAspect, 472.0 / 220.0, 0.01));
	// size not known yet: a 16:9 picture is assumed
	const ItemTransform unknown = partTransform(p, 1920, 1080);
	CHECK_EQ(unknown.cropTop, t.cropTop);
	// a 4:3 camera
	const ItemTransform four = partTransform(p, 1920, 1080, 640, 480);
	CHECK(near(640.0 / double(480 - four.cropTop - four.cropBottom), 472.0 / 220.0, 0.02));
	// a crop BluFox gave: that part of the picture
	p.hasCover = true;
	p.cover = {25, 0, 50, 100};
	const ItemTransform given = partTransform(p, 1920, 1080, 1920, 1080);
	CHECK_EQ(given.cropLeft, 480);
	CHECK_EQ(given.cropRight, 480);
}

// The owner's scene: the camera at its box (not under the chat), every overlay page full-frame and unturned:
// the page draws its box, so OBS must not move or turn it a second time.
void testOwnersScene()
{
	PlanInput in;
	in.templates = {SceneTemplate::Gameplay};
	in.camera = true;
	in.game = GameMode::AnyFullscreen;
	in.overlays = {overlay("a1", OverlayKind::Alerts), overlay("g1", OverlayKind::Goal),
		       overlay("c1", OverlayKind::Chat)};
	SceneLayoutIn s = ownersGameplay();
	s.items[0].rotation = 12; // the chat turned in the Studio
	in.scenes = {s};
	const PlanResult r = planScenes(in);
	CHECK_EQ(r.scenes.size(), size_t(1));
	if (r.scenes.empty())
		return;
	const ScenePlan &plan = r.scenes.front();
	int camera = -1, alerts = -1, goal = -1, chat = -1;
	for (size_t i = 0; i < plan.parts.size(); ++i) {
		const PlannedPart &p = plan.parts[i];
		if (p.key == "camera")
			camera = int(i);
		if (p.key == "overlay:a1")
			alerts = int(i);
		if (p.key == "overlay:g1")
			goal = int(i);
		if (p.key == "overlay:c1")
			chat = int(i);
	}
	CHECK(camera >= 0 && alerts > camera && goal > alerts && chat > goal);
	if (camera < 0 || chat < 0)
		return;
	const ItemTransform cam = partTransform(plan.parts[size_t(camera)], 1920, 1080, 1920, 1080);
	CHECK(near(cam.posX, 1400) && near(cam.posY, 48));
	CHECK(near(cam.boundsX, 472) && near(cam.boundsY, 220));
	for (int i : {alerts, goal, chat}) {
		const PlannedPart &p = plan.parts[size_t(i)];
		const ItemTransform t = partTransform(p, 1920, 1080);
		CHECK(near(t.posX, 0) && near(t.posY, 0));
		CHECK(near(t.boundsX, 1920) && near(t.boundsY, 1080));
		CHECK_EQ(t.rot, 0.0f);
		CHECK(t.cropLeft == 0 && t.cropTop == 0 && t.cropRight == 0 && t.cropBottom == 0);
		CHECK_EQ(t.boundsType, kObsBoundsStretch);
		CHECK(p.sceneId == "game");
	}
	// the painted preview knows where the page draws it
	CHECK(near(plan.parts[size_t(chat)].box.y, 379) && near(plan.parts[size_t(chat)].box.h, 655));
}

} // namespace

// A page made at the canvas's size: placed 1:1 (stretched to the frame), its crop
// (1920 x 1080 page pixels) scaled to the page's size; a 1920 x 1080 page keeps it
void testPageAtCanvasSize()
{
	PlannedPart chat;
	chat.role = PartRole::Overlay;
	chat.fit = Fit::Stretch;
	chat.rect = {0, 64, kRefWidth, kRefHeight - 360};
	chat.crop.top = 360;
	const ItemTransform big = partTransform(chat, 2560, 1440, 2560, 1440);
	CHECK_EQ(big.cropTop, 480);
	CHECK(near(big.boundsX, 2560) && near(big.boundsY, (kRefHeight - 360) * 1440 / 1080.0));
	// what is left of the page fills its box without being scaled up: (1440 - 480) page px -> 960 canvas px
	CHECK(near(big.boundsY, 1440 - 480));
	const ItemTransform same = partTransform(chat, 1920, 1080, 1920, 1080);
	CHECK_EQ(same.cropTop, 360);
	const ItemTransform unknown = partTransform(chat, 2560, 1440);
	CHECK_EQ(unknown.cropTop, 360);
	// a game capture's crop is its own pixels: never scaled
	PlannedPart game = chat;
	game.role = PartRole::Game;
	CHECK_EQ(partTransform(game, 2560, 1440, 2560, 1440).cropTop, 360);
	// the screen page fills the canvas
	PlannedPart screen;
	screen.role = PartRole::Screen;
	screen.fit = Fit::Stretch;
	screen.rect = {0, 0, kRefWidth, kRefHeight};
	const ItemTransform s = partTransform(screen, 2560, 1440, 2560, 1440);
	CHECK(near(s.posX, 0) && near(s.posY, 0) && near(s.boundsX, 2560) && near(s.boundsY, 1440) && s.cropTop == 0);
}

int main()
{
	testPageAtCanvasSize();
	testUnrotated();
	testRotation();
	testCameraCover();
	testOwnersScene();
	TEST_MAIN_END();
}
