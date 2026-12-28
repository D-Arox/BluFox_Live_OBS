// SPDX-License-Identifier: GPL-2.0-or-later
// The vertical picture: which parts each vertical scene gets, the camera's
// crop, and which links may reach OBS.
#include "check.hpp"

#include "url.hpp"
#include "vertical_plan.hpp"

#include <string>

using namespace blufox;

namespace {

PlanOverlay overlay(const char *id, OverlayKind kind, bool combined = false, bool enabled = true)
{
	PlanOverlay o;
	o.id = id;
	o.kind = kind;
	o.hasUrl = true;
	o.enabled = enabled;
	o.combinedChat = combined;
	return o;
}

VerticalItemIn item(const char *id, int z, bool hidden = false)
{
	VerticalItemIn i;
	i.overlayId = id;
	i.z = z;
	i.hidden = hidden;
	i.hasUrl = true;
	return i;
}

void testPlan()
{
	const std::vector<PlanOverlay> overlays{overlay("g1", OverlayKind::Goal), overlay("c1", OverlayKind::Chat),
						overlay("c2", OverlayKind::Chat, true),
						overlay("e1", OverlayKind::Events, false, false)};
	VerticalSceneIn in;
	in.tpl = SceneTemplate::Gameplay;
	in.items = {item("c1", 2), item("g1", 1, true), item("c2", 3), item("e1", 4), item("zz", 5)};
	VerticalCameraIn cam;
	cam.rect = Rect{60, 1240, 960, 540};
	cam.hasCrop = true;
	cam.crop = CropPercent{25, 0, 50, 100};
	in.cameras = {cam};
	in.hasLayers = true;
	const VerticalScenePlan p = planVerticalScene(in, overlays, true);
	// game at the back, then the camera, the overlays by z, the layers page on top
	CHECK_EQ(p.parts.size(), size_t(5));
	CHECK_EQ(p.parts[0].key, std::string("game"));
	CHECK_EQ(p.parts[0].rect.h, kVerticalHeight);
	CHECK_EQ(p.parts[1].key, std::string("camera:0"));
	CHECK(p.parts[1].hasCrop);
	CHECK_EQ(p.parts[1].rect.y, 1240.0);
	CHECK_EQ(p.parts[2].key, std::string("overlay:g1"));
	CHECK(p.parts[2].hidden);
	CHECK_EQ(p.parts[3].key, std::string("overlay:c1"));
	// combined chat (could reach Twitch), a switched-off overlay and an unknown one are left out
	CHECK_EQ(p.parts[4].key, std::string("layers"));

	// no game outside Gameplay; no link: not placed; own scenes are not built
	in.tpl = SceneTemplate::JustChatting;
	in.items[1].hasUrl = false;
	const VerticalScenePlan q = planVerticalScene(in, overlays, true);
	CHECK_EQ(q.parts[0].key, std::string("camera:0"));
	CHECK_EQ(q.parts.size(), size_t(3));
	in.tpl.reset();
	CHECK(planVerticalScene(in, overlays, true).parts.empty());

	// Starting soon in the channel's look: its screen page at the very bottom
	VerticalSceneIn screen;
	screen.tpl = SceneTemplate::StartingSoon;
	screen.items = {item("c1", 0)};
	screen.hasScreenPage = true;
	const VerticalScenePlan sp = planVerticalScene(screen, overlays, true);
	CHECK_EQ(sp.parts.size(), size_t(2));
	CHECK_EQ(sp.parts[0].key, std::string("screen"));
	CHECK(sp.parts[0].role == VerticalRole::Screen);
	CHECK_EQ(sp.parts[0].rect.w, kVerticalWidth);
	CHECK_EQ(sp.parts[0].rect.h, kVerticalHeight);
	CHECK_EQ(sp.parts[1].key, std::string("overlay:c1"));
}

void testCrop()
{
	// a 16:9 camera into a 16:9 box: nothing cut
	const Crop none = coverCrop(1920, 1080, Rect{0, 0, 960, 540}, false, {});
	CHECK(none.none());
	// into a tall box: the middle slice
	const Crop tall = coverCrop(1920, 1080, Rect{0, 0, 540, 960}, false, {});
	CHECK_EQ(tall.top, 0);
	CHECK_EQ(tall.bottom, 0);
	CHECK_EQ(tall.left, tall.right);
	CHECK_EQ(1920 - tall.left - tall.right, 608);
	// a game picture into the whole tall frame
	const Crop game = coverCrop(1920, 1080, Rect{0, 0, 1080, 1920}, false, {});
	CHECK_EQ(1920 - game.left - game.right, 608);
	// the streamer's crop in %
	const Crop own = coverCrop(1920, 1080, Rect{0, 0, 960, 540}, true, CropPercent{25, 10, 50, 50});
	CHECK_EQ(own.left, 480);
	CHECK_EQ(own.top, 108);
	CHECK_EQ(own.right, 480);
	CHECK_EQ(own.bottom, 432);
	// out of range: kept inside the picture
	const Crop edge = coverCrop(1000, 1000, Rect{0, 0, 100, 100}, true, CropPercent{90, 90, 50, 50});
	CHECK_EQ(edge.left, 500);
	CHECK_EQ(edge.right, 0);
	CHECK(coverCrop(0, 0, Rect{0, 0, 1, 1}, false, {}).none());
}

void testUrls()
{
	const std::string page = "https://live.blufox-studio.com/o/AbCdEfGhIjKlMnOpQrStUvWx";
	CHECK(isLiveVerticalOverlayUrl(page + "?scene=game&format=vertical"));
	CHECK(isLiveVerticalOverlayUrl(page + "?product=live&scene=c-art1&format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?scene=game"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?scene=game&format=vertical&x=1"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?scene=nope&format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?scene=game&scene=brb&format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(
		"https://evil.example.com/o/AbCdEfGhIjKlMnOpQrStUvWx?scene=game&format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(
		"http://live.blufox-studio.com/o/AbCdEfGhIjKlMnOpQrStUvWx?scene=game&format=vertical"));
	CHECK(!isLiveVerticalOverlayUrl(page + "?scene=game&format=vertical#x"));
	const std::string layers = "https://live.blufox-studio.com/o/layers/w1/abcdefghijklmnopqrstuvwxyz012345";
	CHECK(isLiveLayersUrl(layers + "?scene=game&format=vertical", true));
	CHECK(isLiveLayersUrl(layers + "?scene=game", false));
	CHECK(!isLiveLayersUrl(layers + "?scene=game", true));
	CHECK(!isLiveLayersUrl(layers + "?scene=game&format=vertical", false));
	CHECK(!isLiveLayersUrl("https://live.blufox-studio.com/o/layers/w1/short?scene=game", false));
	CHECK(!isLiveLayersUrl("https://live.blufox-studio.com/o/layers/w1?scene=game", false));
	// the screen page: the same signed link under /o/screen/, never mixed up with the layers page
	const std::string screen = "https://live.blufox-studio.com/o/screen/w1/abcdefghijklmnopqrstuvwxyz012345";
	CHECK(isLiveScreenUrl(screen + "?scene=starting", false));
	CHECK(isLiveScreenUrl(screen + "?scene=brb&format=vertical", true));
	CHECK(!isLiveScreenUrl(screen + "?scene=brb&format=vertical", false));
	CHECK(!isLiveScreenUrl(screen + "?scene=starting&part=x", false));
	CHECK(!isLiveScreenUrl(layers + "?scene=starting", false));
	CHECK(!isLiveLayersUrl(screen + "?scene=starting", false));
	CHECK(!isLiveScreenUrl("https://evil.example.com/o/screen/w1/abcdefghijklmnopqrstuvwxyz012345?scene=starting",
			       false));
	// the landscape check stays as strict as before
	CHECK(!isLiveOverlayUrl(page + "?scene=game&format=vertical"));
}

} // namespace

int main()
{
	testPlan();
	testCrop();
	testUrls();
	TEST_MAIN_END();
}
