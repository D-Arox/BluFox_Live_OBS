// SPDX-License-Identifier: GPL-2.0-or-later
#include "layout.hpp"

#include "../core/url.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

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

// scenes[].vertical and vertical.on: links only when the server handed out links
// and they are the vertical pages of BluFox Live; a camera's crop only when usable.
void parseVertical(const QJsonObject &o, Layout &l)
{
	const QJsonObject v = o["vertical"].toObject();
	l.verticalOn = v["on"].toBool(false);
	const QJsonArray scenes = o["scenes"].toArray();
	for (const QJsonValue &sv : scenes) {
		if (l.verticalScenes.size() >= 20)
			break;
		const QJsonObject s = sv.toObject();
		const QJsonObject vs = s["vertical"].toObject();
		if (vs.isEmpty())
			continue;
		LayoutVerticalScene scene;
		scene.id = s["id"].toString();
		if (!sceneIdRe().match(scene.id).hasMatch())
			continue;
		bool seen = false;
		for (const LayoutVerticalScene &x : l.verticalScenes)
			seen = seen || x.id == scene.id;
		if (seen)
			continue;
		const QString tpl = s["template"].toString();
		if (parseTemplateId(tpl.toStdString()))
			scene.templateId = tpl;
		scene.arranged = vs["arranged"].toBool(false);
		for (const QJsonValue &iv : vs["items"].toArray()) {
			if (scene.items.size() >= 40)
				break;
			const QJsonObject io = iv.toObject();
			LayoutVerticalItem item;
			item.overlayId = io["overlayId"].toString();
			if (!validId(item.overlayId))
				continue;
			item.hidden = io["hidden"].toBool(false);
			item.z = int(number(io["z"], 0, 1000, scene.items.size()));
			const QString url = io["url"].toString();
			if (l.links && isLiveVerticalOverlayUrl(url.toStdString()))
				item.url = url;
			scene.items.push_back(item);
		}
		for (const QJsonValue &cv : vs["cameras"].toArray()) {
			if (scene.cameras.size() >= 2)
				break;
			const QJsonObject co = cv.toObject();
			VerticalCameraIn cam;
			cam.rect = Rect{number(co["x"], -kVerticalWidth, kVerticalWidth, 0),
					number(co["y"], -kVerticalHeight, kVerticalHeight, 0),
					number(co["width"], 16, kVerticalWidth, 0),
					number(co["height"], 16, kVerticalHeight, 0)};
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
			scene.cameras.push_back(cam);
		}
		const QString layers = vs["layersUrl"].toString();
		if (l.links && isLiveLayersUrl(layers.toStdString(), true))
			scene.layersUrl = layers;
		l.verticalScenes.push_back(scene);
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
		const auto kind = parseOverlayKind(ov["kind"].toString().toStdString());
		if (!kind)
			continue;
		bool duplicate = false;
		for (const LayoutOverlay &seen : l.overlays)
			duplicate = duplicate || seen.id == item.id;
		if (duplicate)
			continue;
		item.kind = *kind;
		item.name = cleanName(ov["name"].toString());
		item.enabled = ov["enabled"].toBool(true);
		item.combinedChat = item.kind == OverlayKind::Chat && ov["combinedChat"].toBool(false);
		const QString url = ov["url"].toString();
		if (l.links && isLiveOverlayUrl(url.toStdString()))
			item.url = url;
		l.overlays.push_back(item);
	}
	parseVertical(o, l);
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
