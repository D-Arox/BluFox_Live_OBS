// SPDX-License-Identifier: GPL-2.0-or-later
#include "layout.hpp"

#include "../core/url.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace blufox {

namespace {

bool validId(const QString &id)
{
	static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,40}$"));
	return re.match(id).hasMatch();
}

// Control characters and line breaks out, spaces folded, at most 64 characters.
QString cleanName(const QString &in)
{
	QString out;
	out.reserve(in.size());
	bool space = false;
	for (const QChar c : in) {
		if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
		    c == QChar::LineSeparator || c == QChar::ParagraphSeparator || c.isSpace()) {
			space = !out.isEmpty();
			continue;
		}
		if (space)
			out += QLatin1Char(' ');
		space = false;
		out += c;
		if (out.size() >= 64)
			break;
	}
	return out;
}

QString isoTime(const QJsonValue &v)
{
	if (!v.isString() || v.toString().size() > 40)
		return QString();
	const QDateTime t = QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
	return t.isValid() ? v.toString() : QString();
}

double number(const QJsonValue &v, double min, double max, double fallback)
{
	if (!v.isDouble())
		return fallback;
	const double d = v.toDouble();
	return std::isfinite(d) ? std::clamp(d, min, max) : fallback;
}

const QRegularExpression &sceneIdRe()
{
	static const QRegularExpression re(QStringLiteral("^(?:game|chatting|starting|brb|ending|c-[a-z0-9]{1,16})$"));
	return re;
}

// A scene's items: links only when the server handed out links and they are
// that scene's pages (with format=vertical in the vertical picture).
QVector<LayoutSceneItem> parseItems(const QJsonArray &list, bool links, bool vertical, const QString &sceneId)
{
	const double fw = vertical ? kVerticalWidth : kRefWidth;
	const double fh = vertical ? kVerticalHeight : kRefHeight;
	QVector<LayoutSceneItem> out;
	for (const QJsonValue &iv : list) {
		if (out.size() >= 40)
			break;
		const QJsonObject io = iv.toObject();
		LayoutSceneItem item;
		item.overlayId = io["overlayId"].toString();
		if (!validId(item.overlayId))
			continue;
		bool seen = false;
		for (const LayoutSceneItem &x : out)
			seen = seen || x.overlayId == item.overlayId;
		if (seen)
			continue;
		item.box = Rect{number(io["x"], -fw, 2 * fw, 0), number(io["y"], -fh, 2 * fh, 0),
				number(io["width"], 0, 2 * fw, 0), number(io["height"], 0, 2 * fh, 0)};
		item.rotation = number(io["rotation"], -360, 360, 0);
		item.opacity = number(io["opacity"], 0, 100, 100);
		item.hidden = io["hidden"].toBool(false);
		item.z = int(number(io["z"], 0, 1000, out.size()));
		const QString url = io["url"].toString();
		const std::string u = url.toStdString();
		// only this scene's page: another scene's draws the box somewhere else
		if (links && (vertical ? isLiveVerticalOverlayUrl(u) : isLiveSceneOverlayUrl(u)) &&
		    QUrlQuery(QUrl(url).query()).queryItemValue(QStringLiteral("scene")) == sceneId)
			item.url = url;
		out.push_back(item);
	}
	return out;
}

// Camera boxes (at most two), each with its crop only when usable.
QVector<CameraBoxIn> parseCameras(const QJsonArray &list, bool vertical)
{
	const double fw = vertical ? kVerticalWidth : kRefWidth;
	const double fh = vertical ? kVerticalHeight : kRefHeight;
	QVector<CameraBoxIn> out;
	for (const QJsonValue &cv : list) {
		if (out.size() >= 2)
			break;
		const QJsonObject co = cv.toObject();
		CameraBoxIn cam;
		cam.rect = Rect{number(co["x"], -fw, fw, 0), number(co["y"], -fh, fh, 0),
				number(co["width"], 16, fw, 0), number(co["height"], 16, fh, 0)};
		if (cam.rect.empty())
			continue;
		const QJsonObject crop = co["crop"].toObject();
		if (crop["width"].isDouble() && crop["height"].isDouble()) {
			cam.hasCrop = true;
			cam.crop.w = number(crop["width"], 1, 100, 100);
			cam.crop.h = number(crop["height"], 1, 100, 100);
			cam.crop.x = number(crop["x"], 0, 100 - cam.crop.w, 0);
			cam.crop.y = number(crop["y"], 0, 100 - cam.crop.h, 0);
		}
		out.push_back(cam);
	}
	return out;
}

// scenes[] (landscape), scenes[].vertical and vertical.on.
void parseScenes(const QJsonObject &o, Layout &l)
{
	const QJsonObject v = o["vertical"].toObject();
	l.verticalOn = v["on"].toBool(false);
	const QJsonArray scenes = o["scenes"].toArray();
	for (const QJsonValue &sv : scenes) {
		if (l.scenes.size() >= 20)
			break;
		const QJsonObject s = sv.toObject();
		LayoutScene scene;
		scene.id = s["id"].toString();
		if (!sceneIdRe().match(scene.id).hasMatch())
			continue;
		bool seen = false;
		for (const LayoutScene &x : l.scenes)
			seen = seen || x.id == scene.id;
		if (seen)
			continue;
		const QString tpl = s["template"].toString();
		if (parseTemplateId(tpl.toStdString()))
			scene.templateId = tpl;
		scene.name = cleanName(s["name"].toString());
		scene.items = parseItems(s["items"].toArray(), l.links, false, scene.id);
		scene.cameras = parseCameras(s["cameras"].toArray(), false);
		const QJsonObject tr = s["transition"].toObject();
		const QString kind = tr["kind"].toString();
		if (kind == QLatin1String("cut") || kind == QLatin1String("fade")) {
			scene.transitionKind = kind;
			scene.transitionMs = kind == QLatin1String("fade") ? int(number(tr["ms"], 0, 5000, 300)) : 0;
		}
		const QString layers = s["layersUrl"].toString();
		if (l.links && isLiveLayersUrl(layers.toStdString(), false))
			scene.layersUrl = layers;
		// only with links: without them no BluFox page reaches OBS, and the builder's own text stays
		const QString screen = s["screen"].toString();
		if (l.links && (screen == QLatin1String("placed") || screen == QLatin1String("overlay") ||
				screen == QLatin1String("look")))
			scene.screen = screen;
		const QString screenUrl = s["screenUrl"].toString();
		if (scene.screen == QLatin1String("look")) {
			if (isLiveScreenUrl(screenUrl.toStdString(), false))
				scene.screenUrl = screenUrl;
			else
				scene.screen.clear(); // no page to draw it: the builder's own text stays
		}
		l.scenes.push_back(scene);

		const QJsonObject vs = s["vertical"].toObject();
		if (vs.isEmpty())
			continue;
		LayoutVerticalScene vertical;
		vertical.id = scene.id;
		vertical.templateId = scene.templateId;
		vertical.arranged = vs["arranged"].toBool(false);
		vertical.items = parseItems(vs["items"].toArray(), l.links, true, scene.id);
		vertical.cameras = parseCameras(vs["cameras"].toArray(), true);
		const QString vlayers = vs["layersUrl"].toString();
		if (l.links && isLiveLayersUrl(vlayers.toStdString(), true))
			vertical.layersUrl = vlayers;
		const QString vscreen = vs["screenUrl"].toString();
		if (scene.screen == QLatin1String("look") && isLiveScreenUrl(vscreen.toStdString(), true))
			vertical.screenUrl = vscreen;
		l.verticalScenes.push_back(vertical);
	}
}

} // namespace

bool parseLayout(const QByteArray &json, Layout &out)
{
	if (json.size() > 256 * 1024)
		return false;
	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return false;
	const QJsonObject o = doc.object();
	if (!o["overlays"].isArray() || !o["version"].isDouble())
		return false;
	const double version = o["version"].toDouble();
	if (version < 0 || version > 2147483647.0 || version != double(qint64(version)))
		return false;
	Layout l;
	l.version = int(version);
	l.sentAt = isoTime(o["sentAt"]);
	l.overlaysChangedAt = isoTime(o["overlaysChangedAt"]);
	l.links = o["links"].toBool(false);
	const QJsonArray list = o["overlays"].toArray();
	for (const QJsonValue &v : list) {
		if (l.overlays.size() >= kLayoutMaxOverlays)
			break;
		if (!v.isObject())
			continue;
		const QJsonObject ov = v.toObject();
		LayoutOverlay item;
		item.id = ov["id"].toString();
		if (!validId(item.id))
			continue;
		// a kind this plugin has no name for is still a BluFox page: placed as "other"
		static const QRegularExpression kindRe(QStringLiteral("^[a-z]{2,20}$"));
		const QString kindId = ov["kind"].toString();
		if (!kindRe.match(kindId).hasMatch() || kindId == QLatin1String("other"))
			continue;
		const auto kind = parseOverlayKind(kindId.toStdString());
		bool duplicate = false;
		for (const LayoutOverlay &seen : l.overlays)
			duplicate = duplicate || seen.id == item.id;
		if (duplicate)
			continue;
		item.kind = kind.value_or(OverlayKind::Other);
		item.kindId = kindId;
		item.name = cleanName(ov["name"].toString());
		item.enabled = ov["enabled"].toBool(true);
		item.combinedChat = item.kind == OverlayKind::Chat && ov["combinedChat"].toBool(false);
		const QString url = ov["url"].toString();
		if (l.links && isLiveOverlayUrl(url.toStdString()))
			item.url = url;
		l.overlays.push_back(item);
	}
	parseScenes(o, l);
	out = l;
	return true;
}

std::vector<PlanOverlay> planOverlays(const Layout &layout)
{
	std::vector<PlanOverlay> out;
	for (const LayoutOverlay &o : layout.overlays) {
		PlanOverlay p;
		p.id = o.id.toStdString();
		p.kind = o.kind;
		p.enabled = o.enabled;
		p.hasUrl = !o.url.isEmpty();
		p.combinedChat = o.combinedChat;
		out.push_back(p);
	}
	return out;
}

const LayoutOverlay *findOverlay(const Layout &layout, const QString &id)
{
	for (const LayoutOverlay &o : layout.overlays)
		if (o.id == id)
			return &o;
	return nullptr;
}

std::optional<SceneLayoutIn> sceneLayoutIn(const LayoutScene &scene)
{
	const auto tpl = parseTemplateId(scene.templateId.toStdString());
	if (!tpl)
		return std::nullopt;
	SceneLayoutIn in;
	in.id = scene.id.toStdString();
	in.tpl = *tpl;
	for (const LayoutSceneItem &i : scene.items) {
		SceneItemIn item;
		item.overlayId = i.overlayId.toStdString();
		item.box = i.box;
		item.rotation = i.rotation;
		item.opacity = i.opacity;
		item.hidden = i.hidden;
		item.z = i.z;
		item.hasUrl = !i.url.isEmpty();
		in.items.push_back(item);
	}
	in.cameras.assign(scene.cameras.begin(), scene.cameras.end());
	in.hasLayers = !scene.layersUrl.isEmpty();
	in.screenDrawn = !scene.screen.isEmpty();
	in.hasScreenPage = !scene.screenUrl.isEmpty();
	return in;
}

const LayoutScene *findScene(const Layout &layout, SceneTemplate tpl)
{
	for (const LayoutScene &s : layout.scenes)
		if (parseTemplateId(s.templateId.toStdString()) == tpl)
			return &s;
	return nullptr;
}

bool sceneDeletedInStudio(const Layout &layout, SceneTemplate tpl)
{
	return !layout.scenes.isEmpty() && findScene(layout, tpl) == nullptr;
}

QString sceneItemUrl(const Layout &layout, const QString &sceneId, const QString &overlayId)
{
	for (const LayoutScene &s : layout.scenes)
		if (s.id == sceneId)
			for (const LayoutSceneItem &i : s.items)
				if (i.overlayId == overlayId)
					return i.url;
	return QString();
}

VerticalSceneIn verticalSceneIn(const LayoutVerticalScene &scene)
{
	VerticalSceneIn in;
	in.tpl = parseTemplateId(scene.templateId.toStdString());
	for (const LayoutVerticalItem &i : scene.items) {
		VerticalItemIn item;
		item.overlayId = i.overlayId.toStdString();
		item.hidden = i.hidden;
		item.z = i.z;
		item.hasUrl = !i.url.isEmpty();
		in.items.push_back(item);
	}
	in.cameras.assign(scene.cameras.begin(), scene.cameras.end());
	in.hasLayers = !scene.layersUrl.isEmpty();
	in.hasScreenPage = !scene.screenUrl.isEmpty();
	return in;
}

const LayoutVerticalScene *findVerticalScene(const Layout &layout, SceneTemplate tpl)
{
	for (const LayoutVerticalScene &s : layout.verticalScenes)
		if (parseTemplateId(s.templateId.toStdString()) == tpl)
			return &s;
	return nullptr;
}

} // namespace blufox
