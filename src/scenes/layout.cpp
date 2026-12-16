// SPDX-License-Identifier: GPL-2.0-or-later
#include "layout.hpp"

#include "../core/url.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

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

} // namespace blufox
