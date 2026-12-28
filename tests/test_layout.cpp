// SPDX-License-Identifier: GPL-2.0-or-later
// The layout from BluFox: strict parsing, and which links may reach OBS.
#include "check.hpp"

#include "layout.hpp"
#include "url.hpp"

#include <QByteArray>
#include <QString>

using namespace blufox;

namespace {

const char *kToken = "AbCdEfGhIjKlMnOpQrStUvWxYz0123456789_-abcde";

QByteArray layoutJson(const QString &overlays, bool links = true, const QString &version = QStringLiteral("3"))
{
	return QStringLiteral(
		       R"({"version":%1,"sentAt":"2026-12-12T08:00:00.000Z","overlaysChangedAt":"2026-12-11T09:00:00.000Z","links":%2,"overlays":[%3]})")
		.arg(version, links ? QStringLiteral("true") : QStringLiteral("false"), overlays)
		.toUtf8();
}

QString overlayJson(const QString &id, const QString &kind, const QString &url, bool combined = false)
{
	return QStringLiteral(R"({"id":"%1","kind":"%2","name":"%2","enabled":true,"url":"%3","combinedChat":%4})")
		.arg(id, kind, url, combined ? QStringLiteral("true") : QStringLiteral("false"));
}

QString link(const char *host = "live.blufox-studio.com", const char *suffix = "")
{
	return QStringLiteral("https://%1/o/%2%3")
		.arg(QString::fromLatin1(host), QString::fromLatin1(kToken), QString::fromLatin1(suffix));
}

void testOverlayUrls()
{
	CHECK(isLiveOverlayUrl(link().toStdString()));
	CHECK(isLiveOverlayUrl(link("live.blufox-studio.com", "?product=live").toStdString()));
	CHECK(isLiveOverlayUrl(link("staging.blufox-studio.com").toStdString()));
	// not https, another host, a look-alike host, user info, a port
	CHECK(!isLiveOverlayUrl(
		QString(link()).replace(QStringLiteral("https"), QStringLiteral("http")).toStdString()));
	CHECK(!isLiveOverlayUrl(link("live.blufox-studio.com.evil.example").toStdString()));
	CHECK(!isLiveOverlayUrl(link("evil-blufox-studio.com").toStdString()));
	CHECK(!isLiveOverlayUrl(std::string("https://x@live.blufox-studio.com/o/") + kToken));
	CHECK(!isLiveOverlayUrl(std::string("https://live.blufox-studio.com:8443/o/") + kToken));
	// another path, a short or odd token, extra query or a fragment
	CHECK(!isLiveOverlayUrl(std::string("https://live.blufox-studio.com/x/") + kToken));
	CHECK(!isLiveOverlayUrl("https://live.blufox-studio.com/o/short"));
	CHECK(!isLiveOverlayUrl(std::string("https://live.blufox-studio.com/o/") + kToken + "/more"));
	CHECK(!isLiveOverlayUrl(std::string("https://live.blufox-studio.com/o/") + kToken + "?a=b"));
	CHECK(!isLiveOverlayUrl(std::string("https://live.blufox-studio.com/o/") + kToken + "#x"));
	CHECK(!isLiveOverlayUrl("https://live.blufox-studio.com/o/" + std::string(200, 'a')));
	CHECK(!isLiveOverlayUrl("javascript:alert(1)"));
	CHECK(!isLiveOverlayUrl("file:///etc/passwd"));
	CHECK(!isLiveOverlayUrl(""));
}

void testParse()
{
	Layout l;
	const QString list =
		overlayJson(QStringLiteral("o1"), QStringLiteral("alerts"), link()) + QLatin1Char(',') +
		overlayJson(QStringLiteral("o2"), QStringLiteral("chat"), link(), true) + QLatin1Char(',') +
		overlayJson(QStringLiteral("o3"), QStringLiteral("goal"), QStringLiteral("https://evil.example/o/x"));
	CHECK(parseLayout(layoutJson(list), l));
	CHECK_EQ(l.version, 3);
	CHECK(l.links);
	CHECK(l.sentAt == QStringLiteral("2026-12-12T08:00:00.000Z"));
	CHECK_EQ(l.overlays.size(), 3);
	if (l.overlays.size() == 3) {
		CHECK(l.overlays[0].kind == OverlayKind::Alerts && l.overlays[0].url == link());
		CHECK(l.overlays[1].combinedChat);
		// a link to anywhere else is dropped; the overlay stays, without one
		CHECK(l.overlays[2].url.isEmpty());
	}
	const auto plan = planOverlays(l);
	CHECK_EQ(plan.size(), size_t(3));
	CHECK(plan[0].hasUrl && !plan[2].hasUrl && plan[1].combinedChat);
	CHECK(findOverlay(l, QStringLiteral("o2")) != nullptr);
	CHECK(findOverlay(l, QStringLiteral("nope")) == nullptr);
}

void testLinksOff()
{
	// "links": false (not allowed to see them): even a valid-looking link is ignored
	Layout l;
	CHECK(parseLayout(layoutJson(overlayJson(QStringLiteral("o1"), QStringLiteral("alerts"), link()), false), l));
	CHECK(!l.links);
	CHECK(l.overlays.size() == 1 && l.overlays[0].url.isEmpty());
}

void testDropped()
{
	Layout l;
	const QString list =
		overlayJson(QStringLiteral("o1"), QStringLiteral("Not a kind!"), link()) +
		QLatin1Char(',') + // not a kind at all
		overlayJson(QStringLiteral("bad id!"), QStringLiteral("alerts"), link()) + QLatin1Char(',') +
		overlayJson(QString(41, QLatin1Char('a')), QStringLiteral("alerts"), link()) + QLatin1Char(',') +
		overlayJson(QStringLiteral("o5"), QStringLiteral("alerts"), link()) + QLatin1Char(',') +
		overlayJson(QStringLiteral("o5"), QStringLiteral("goal"), link()) + QLatin1Char(',') + // duplicate id
		QStringLiteral("42,null,\"x\"") + QLatin1Char(',') +
		overlayJson(QStringLiteral("o6"), QStringLiteral("goal"), link(), true); // combined only for chat
	CHECK(parseLayout(layoutJson(list), l));
	CHECK_EQ(l.overlays.size(), 2);
	if (l.overlays.size() == 2) {
		CHECK(l.overlays[0].id == QStringLiteral("o5") && l.overlays[0].kind == OverlayKind::Alerts);
		CHECK(!l.overlays[1].combinedChat);
	}
}

void testNames()
{
	Layout l;
	// a line break, a bell and a right-to-left override (as JSON escapes) are taken out
	const QString escapes = QStringLiteral("\\n") + QStringLiteral("alerts\\u0007\\u202e");
	const QByteArray json = layoutJson(
		QStringLiteral(R"({"id":"o1","kind":"alerts","name":"  My%1  overlay  ","enabled":false,"url":null})")
			.arg(escapes) +
		QStringLiteral(R"(,{"id":"o2","kind":"goal","name":"%1"})").arg(QString(200, QLatin1Char('g'))));
	CHECK(parseLayout(json, l));
	CHECK_EQ(l.overlays.size(), 2);
	if (l.overlays.size() == 2) {
		CHECK(l.overlays[0].name == QStringLiteral("My alerts overlay"));
		CHECK(!l.overlays[0].enabled);
		CHECK(l.overlays[0].url.isEmpty());
		CHECK_EQ(l.overlays[1].name.size(), 64);
		CHECK(l.overlays[1].enabled); // missing: on
	}
}

void testRejected()
{
	Layout l;
	l.version = 99;
	CHECK(!parseLayout(QByteArray(), l));
	CHECK(!parseLayout("[]", l));
	CHECK(!parseLayout("{", l));
	CHECK(!parseLayout(R"({"version":1})", l));                 // no overlays
	CHECK(!parseLayout(R"({"overlays":[]})", l));               // no version
	CHECK(!parseLayout(R"({"version":"1","overlays":[]})", l)); // not a number
	CHECK(!parseLayout(R"({"version":-1,"overlays":[]})", l));
	CHECK(!parseLayout(R"({"version":1.5,"overlays":[]})", l));
	CHECK(!parseLayout(R"({"version":1e12,"overlays":[]})", l));
	CHECK(!parseLayout(QByteArray(300 * 1024, ' ') + "{}", l));
	CHECK_EQ(l.version, 99); // a failed parse leaves the old layout alone
	CHECK(parseLayout(R"({"version":0,"overlays":[],"sentAt":"yesterday","overlaysChangedAt":5})", l));
	CHECK_EQ(l.version, 0);
	CHECK(l.sentAt.isEmpty() && l.overlaysChangedAt.isEmpty() && !l.links);
}

void testMostOverlays()
{
	QString list;
	for (int i = 0; i < kLayoutMaxOverlays + 20; ++i) {
		if (i)
			list += QLatin1Char(',');
		list += overlayJson(QStringLiteral("o%1").arg(i), QStringLiteral("goal"), link());
	}
	Layout l;
	CHECK(parseLayout(layoutJson(list), l));
	CHECK_EQ(l.overlays.size(), kLayoutMaxOverlays);
}

} // namespace

// The vertical picture (scenes[].vertical, vertical.on): parsed, links checked, crops kept in range.
void testVertical()
{
	const QString page = QStringLiteral("https://live.blufox-studio.com/o/") + kToken;
	const QString layers =
		QStringLiteral("https://live.blufox-studio.com/o/layers/w1/abcdefghijklmnopqrstuvwxyz012345");
	const QString scenes =
		QStringLiteral(
			R"("vertical":{"on":true,"frame":{"width":1080,"height":1920}},"scenes":[)"
			R"({"id":"game","template":"gameplay","name":"","items":[],"vertical":{"arranged":true,"items":[)"
			R"({"overlayId":"g1","kind":"goal","url":"%1?scene=game&format=vertical","hidden":false,"z":1},)"
			R"({"overlayId":"c1","kind":"chat","url":"%1?scene=game","hidden":true,"z":0},)"
			R"({"overlayId":"bad id","url":"%1?scene=game&format=vertical"}],)"
			R"("cameras":[{"x":60,"y":1240,"width":960,"height":540,"crop":{"x":90,"y":0,"width":40,"height":100}},)"
			R"({"x":60,"y":60,"width":960,"height":540,"crop":null},{"x":0,"y":0,"width":10,"height":10}],)"
			R"("layersUrl":"%2?scene=game&format=vertical"}},)"
			R"({"id":"c-art","template":null,"name":"Art","items":[],"vertical":{"items":[],"cameras":[],"layersUrl":null}},)"
			R"({"id":"nope!","template":"ending","vertical":{"items":[]}}])")
			.arg(page, layers);
	const QByteArray json =
		QStringLiteral(R"({"version":4,"sentAt":null,"overlaysChangedAt":null,"links":true,"overlays":[],%1})")
			.arg(scenes)
			.toUtf8();
	Layout l;
	CHECK(parseLayout(json, l));
	CHECK(l.verticalOn);
	CHECK_EQ(l.verticalScenes.size(), qsizetype(2));
	const LayoutVerticalScene &g = l.verticalScenes[0];
	CHECK(g.templateId == QStringLiteral("gameplay"));
	CHECK(g.arranged);
	CHECK_EQ(g.items.size(), qsizetype(2));
	CHECK(g.items[0].url == page + QStringLiteral("?scene=game&format=vertical"));
	// a landscape link is not a vertical page
	CHECK(g.items[1].url.isEmpty());
	CHECK(g.items[1].hidden);
	CHECK_EQ(g.cameras.size(), qsizetype(2));
	CHECK(g.cameras[0].hasCrop);
	CHECK_EQ(g.cameras[0].crop.x, 60.0);
	CHECK(!g.cameras[1].hasCrop);
	CHECK(!g.layersUrl.isEmpty());
	CHECK(findVerticalScene(l, SceneTemplate::Gameplay) == &g);
	CHECK(findVerticalScene(l, SceneTemplate::Ending) == nullptr);
	const VerticalSceneIn in = verticalSceneIn(g);
	CHECK(in.tpl == SceneTemplate::Gameplay);
	CHECK(in.items[0].hasUrl && !in.items[1].hasUrl);
	CHECK(in.hasLayers);
	CHECK(!verticalSceneIn(l.verticalScenes[1]).tpl);

	// without links nothing reaches OBS; an older server: off, no scenes
	Layout off;
	CHECK(parseLayout(QByteArray(json).replace("\"links\":true", "\"links\":false"), off));
	CHECK(off.verticalScenes[0].items[0].url.isEmpty());
	CHECK(off.verticalScenes[0].layersUrl.isEmpty());
	Layout old;
	CHECK(parseLayout(layoutJson(QString()), old));
	CHECK(!old.verticalOn);
	CHECK(old.verticalScenes.isEmpty());
}

// Starting soon / BRB / Ending drawn by BluFox (scenes[].screen, screenUrl): read, links checked.
void testScreens()
{
	const QString page = QStringLiteral("https://live.blufox-studio.com/o/") + kToken;
	const QString screen =
		QStringLiteral("https://live.blufox-studio.com/o/screen/w1/abcdefghijklmnopqrstuvwxyz012345");
	const QString layers =
		QStringLiteral("https://live.blufox-studio.com/o/layers/w1/abcdefghijklmnopqrstuvwxyz012345");
	const QString scenes =
		QStringLiteral(
			R"("scenes":[)"
			R"({"id":"starting","template":"starting-soon","name":"","items":[],"screen":"look",)"
			R"("screenUrl":"%1?scene=starting","vertical":{"items":[],"cameras":[],"screenUrl":"%1?scene=starting&format=vertical"}},)"
			R"({"id":"brb","template":"be-right-back","name":"","items":[{"overlayId":"s1","kind":"screens","x":0,"y":0,)"
			R"("width":1920,"height":1080,"url":"%3?scene=brb","z":-1}],"screen":"overlay","screenUrl":"%1?scene=brb"},)"
			R"({"id":"ending","template":"ending","name":"","items":[],"screen":"look","screenUrl":"%2?scene=ending"},)"
			R"({"id":"game","template":"gameplay","name":"","items":[],"screen":"sideways"}])")
			.arg(screen, layers, page);
	const QByteArray json =
		QStringLiteral(R"({"version":5,"sentAt":null,"overlaysChangedAt":null,"links":true,"overlays":[],%1})")
			.arg(scenes)
			.toUtf8();
	Layout l;
	CHECK(parseLayout(json, l));
	CHECK_EQ(l.scenes.size(), qsizetype(4));
	if (l.scenes.size() != 4)
		return;
	CHECK(l.scenes[0].screen == QStringLiteral("look"));
	CHECK(l.scenes[0].screenUrl == screen + QStringLiteral("?scene=starting"));
	CHECK(l.verticalScenes[0].screenUrl == screen + QStringLiteral("?scene=starting&format=vertical"));
	const auto in = sceneLayoutIn(l.scenes[0]);
	CHECK(in && in->screenDrawn && in->hasScreenPage);
	CHECK(verticalSceneIn(l.verticalScenes[0]).hasScreenPage);
	// a screen overlay among the items: drawn, but no screen page (only "look" has one)
	CHECK(l.scenes[1].screen == QStringLiteral("overlay"));
	CHECK(l.scenes[1].screenUrl.isEmpty());
	const auto brb = sceneLayoutIn(l.scenes[1]);
	CHECK(brb && brb->screenDrawn && !brb->hasScreenPage);
	// a layers link is not a screen page (so the builder's own text stays); an unknown value is no screen
	CHECK(l.scenes[2].screen.isEmpty() && l.scenes[2].screenUrl.isEmpty());
	CHECK(l.scenes[3].screen.isEmpty());
	const auto game = sceneLayoutIn(l.scenes[3]);
	CHECK(game && !game->screenDrawn);
	// without links no BluFox page reaches OBS: the builder's own background and text stay
	Layout off;
	CHECK(parseLayout(QByteArray(json).replace("\"links\":true", "\"links\":false"), off));
	CHECK(off.scenes[0].screen.isEmpty() && off.scenes[0].screenUrl.isEmpty());
	CHECK(off.scenes[1].screen.isEmpty());
}

// A kind this plugin has no name for (the overlay pack's, Live 3.0's) stays: its page draws itself.
void testOtherKinds()
{
	Layout l;
	const QString list = overlayJson(QStringLiteral("h1"), QStringLiteral("hype"), link()) + QLatin1Char(',') +
			     overlayJson(QStringLiteral("x1"), QStringLiteral("other"), link()) + QLatin1Char(',') +
			     overlayJson(QStringLiteral("x2"), QStringLiteral("x"), link());
	CHECK(parseLayout(layoutJson(list), l));
	CHECK_EQ(l.overlays.size(), qsizetype(1));
	if (l.overlays.size() == 1) {
		CHECK(l.overlays[0].kind == OverlayKind::Other);
		CHECK(l.overlays[0].kindId == QStringLiteral("hype"));
		CHECK(!l.overlays[0].url.isEmpty());
	}
}

void testSceneOverlayUrls()
{
	const std::string page = std::string("https://live.blufox-studio.com/o/") + kToken;
	CHECK(isLiveSceneOverlayUrl(page + "?scene=game"));
	CHECK(isLiveSceneOverlayUrl(page + "?scene=c-duo&product=live"));
	CHECK(isLiveSceneOverlayUrl(page + "?product=live&scene=brb"));
	CHECK(!isLiveSceneOverlayUrl(page));                                 // no scene
	CHECK(!isLiveSceneOverlayUrl(page + "?scene=game&format=vertical")); // the vertical page
	CHECK(!isLiveSceneOverlayUrl(page + "?scene=Game"));
	CHECK(!isLiveSceneOverlayUrl(page + "?scene=game&scene=brb"));
	CHECK(!isLiveSceneOverlayUrl(page + "?scene=game&x=1"));
	CHECK(!isLiveSceneOverlayUrl(page + "?scene=game#x"));
	CHECK(!isLiveSceneOverlayUrl(std::string("https://evil.example/o/") + kToken + "?scene=game"));
	CHECK(!isLiveSceneOverlayUrl(std::string("http://live.blufox-studio.com/o/") + kToken + "?scene=game"));
	CHECK(!isLiveSceneOverlayUrl(
		"https://live.blufox-studio.com/o/layers/w1/abcdefghijklmnopqrstuvwxyz012345?scene=game"));
}

// The owner's Gameplay scene as GET /obs/layout sends it: every box, the camera box, the transition, the links.
void testScenes()
{
	const QString page = QStringLiteral("https://live.blufox-studio.com/o/") + kToken;
	const QString layers =
		QStringLiteral("https://live.blufox-studio.com/o/layers/w1/abcdefghijklmnopqrstuvwxyz012345");
	const QString scenes =
		QStringLiteral(
			R"("scenes":[)"
			R"({"id":"game","template":"gameplay","name":"","items":[)"
			R"({"overlayId":"a1","kind":"alerts","x":410,"y":140,"width":1100,"height":400,"scale":1,"rotation":0,"opacity":100,"hidden":false,"z":0,"url":"%1?scene=game"},)"
			R"({"overlayId":"g1","kind":"goal","x":1400,"y":280,"width":472,"height":70,"scale":0.726,"rotation":0,"opacity":100,"hidden":false,"z":1,"url":"%1?scene=game"},)"
			R"({"overlayId":"c1","kind":"chat","x":1400,"y":379,"width":472,"height":655,"scale":1.004,"rotation":12.5,"opacity":80,"hidden":true,"z":2,"url":"%1?scene=game"},)"
			R"({"overlayId":"c1","kind":"chat","x":0,"y":0,"width":1,"height":1,"url":"%1?scene=game"},)"
			R"({"overlayId":"e1","kind":"events","x":0,"y":0,"width":300,"height":200,"url":"%1?scene=brb"},)"
			R"({"overlayId":"v1","kind":"goal","x":0,"y":0,"width":300,"height":200,"url":"%1"},)"
			R"({"overlayId":"bad id","x":0,"y":0,"width":300,"height":200,"url":"%1?scene=game"}],)"
			R"("cameras":[{"x":1400,"y":48,"width":472,"height":220},{"x":0,"y":0,"width":4,"height":4}],)"
			R"("transition":{"kind":"fade","ms":450},"layersUrl":"%2?scene=game"},)"
			R"({"id":"starting","template":"starting-soon","name":"","items":[],"cameras":[],"transition":{"kind":"cut","ms":0},"layersUrl":"%2?scene=game&format=vertical"},)"
			R"({"id":"c-duo","template":null,"name":"Duo
night","items":[],"transition":{"kind":"wipe","ms":9}},)"
			R"({"id":"game","template":"gameplay","name":"","items":[]}])")
			.arg(page, layers);
	const QByteArray json =
		QStringLiteral(R"({"version":7,"sentAt":null,"overlaysChangedAt":null,"links":true,"overlays":[],%1})")
			.arg(scenes)
			.toUtf8();
	Layout l;
	CHECK(parseLayout(json, l));
	CHECK_EQ(l.scenes.size(), qsizetype(3)); // the second "game" is dropped
	const LayoutScene &g = l.scenes[0];
	CHECK(g.templateId == QStringLiteral("gameplay"));
	CHECK_EQ(g.items.size(), qsizetype(5)); // the bad id and the second c1 are dropped
	CHECK(g.items[1].overlayId == QStringLiteral("g1"));
	CHECK_EQ(g.items[1].box.x, 1400.0);
	CHECK_EQ(g.items[1].box.y, 280.0);
	CHECK_EQ(g.items[1].box.w, 472.0);
	CHECK_EQ(g.items[1].box.h, 70.0);
	CHECK(g.items[1].url == page + QStringLiteral("?scene=game"));
	CHECK_EQ(g.items[2].rotation, 12.5);
	CHECK_EQ(g.items[2].opacity, 80.0);
	CHECK(g.items[2].hidden);
	CHECK_EQ(g.items[2].z, 2);
	// another scene's page and the plain link are not this scene's page
	CHECK(g.items[3].url.isEmpty());
	CHECK(g.items[4].url.isEmpty());
	CHECK_EQ(g.cameras.size(), qsizetype(2)); // the tiny one is made 16 x 16
	CHECK_EQ(g.cameras[0].rect.x, 1400.0);
	CHECK_EQ(g.cameras[0].rect.h, 220.0);
	CHECK(g.transitionKind == QStringLiteral("fade"));
	CHECK_EQ(g.transitionMs, 450);
	CHECK(g.layersUrl == layers + QStringLiteral("?scene=game"));
	CHECK(l.scenes[1].transitionKind == QStringLiteral("cut"));
	CHECK_EQ(l.scenes[1].transitionMs, 0);
	CHECK(l.scenes[1].layersUrl.isEmpty()); // the vertical layers page is not the landscape one
	CHECK(l.scenes[2].templateId.isEmpty());
	CHECK(l.scenes[2].name == QStringLiteral("Duo night"));
	CHECK(l.scenes[2].transitionKind.isEmpty());

	CHECK(findScene(l, SceneTemplate::Gameplay) == &g);
	CHECK(findScene(l, SceneTemplate::Ending) == nullptr);
	CHECK(!sceneDeletedInStudio(l, SceneTemplate::Gameplay));
	CHECK(sceneDeletedInStudio(l, SceneTemplate::Ending));
	CHECK(!sceneDeletedInStudio(Layout{}, SceneTemplate::Ending));
	CHECK(sceneItemUrl(l, QStringLiteral("game"), QStringLiteral("c1")) == page + QStringLiteral("?scene=game"));
	CHECK(sceneItemUrl(l, QStringLiteral("starting"), QStringLiteral("c1")).isEmpty());

	const auto in = sceneLayoutIn(g);
	CHECK(in.has_value());
	if (in) {
		CHECK(in->id == "game" && in->tpl == SceneTemplate::Gameplay);
		CHECK_EQ(in->items.size(), size_t(5));
		CHECK(in->items[2].hasUrl && in->items[2].hidden && in->items[2].rotation == 12.5);
		CHECK(!in->items[3].hasUrl);
		CHECK_EQ(in->cameras.size(), size_t(2));
		CHECK(in->hasLayers);
	}
	CHECK(!sceneLayoutIn(l.scenes[2])); // the streamer's own scenes aren't built

	// without links nothing reaches OBS
	Layout off;
	CHECK(parseLayout(QByteArray(json).replace("\"links\":true", "\"links\":false"), off));
	CHECK(off.scenes[0].items[0].url.isEmpty());
	CHECK(off.scenes[0].layersUrl.isEmpty());
	CHECK_EQ(off.scenes[0].cameras.size(), qsizetype(2));
}

int main()
{
	testOtherKinds();
	testSceneOverlayUrls();
	testScenes();
	testVertical();
	testScreens();
	testOverlayUrls();
	testParse();
	testLinksOff();
	testDropped();
	testNames();
	testRejected();
	testMostOverlays();
	TEST_MAIN_END();
}
