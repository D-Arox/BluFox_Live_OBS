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
		overlayJson(QStringLiteral("o1"), QStringLiteral("nonsense"), link()) +
		QLatin1Char(',') + // unknown kind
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

int main()
{
	testVertical();
	testOverlayUrls();
	testParse();
	testLinksOff();
	testDropped();
	testNames();
	testRejected();
	testMostOverlays();
	TEST_MAIN_END();
}
