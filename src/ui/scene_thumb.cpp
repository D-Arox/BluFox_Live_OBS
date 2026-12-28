// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_thumb.hpp"

#include "i18n.hpp"
#include "theme.hpp"

#include <QLinearGradient>
#include <QPainterPath>
#include <QRadialGradient>

namespace blufox {

namespace {

QColor rgb(uint32_t c)
{
	return QColor(int((c >> 16) & 0xff), int((c >> 8) & 0xff), int(c & 0xff));
}

// A game picture: dusk sky and two mountain ridges (the boards' GAME art).
void paintGame(QPainter &p, const QRectF &r)
{
	QLinearGradient sky(r.topLeft(), r.bottomLeft());
	sky.setColorAt(0.0, QColor(0x2b, 0x3f, 0x73));
	sky.setColorAt(0.5, QColor(0x5b, 0x4a, 0x8a));
	sky.setColorAt(0.75, QColor(0xc0, 0x68, 0x8a));
	sky.setColorAt(1.0, QColor(0xf3, 0xa7, 0x6a));
	p.fillRect(r, sky);
	auto ridge = [&](const std::initializer_list<QPointF> &pts, const QColor &c) {
		QPainterPath path;
		bool first = true;
		for (const QPointF &pt : pts) {
			const QPointF at(r.left() + pt.x() / 160.0 * r.width(), r.top() + pt.y() / 90.0 * r.height());
			if (first)
				path.moveTo(at);
			else
				path.lineTo(at);
			first = false;
		}
		path.lineTo(r.bottomRight());
		path.lineTo(r.bottomLeft());
		path.closeSubpath();
		p.fillPath(path, c);
	};
	ridge({{0, 62}, {18, 48}, {30, 56}, {48, 38}, {66, 54}, {84, 42}, {104, 58}, {122, 44}, {140, 52}, {160, 40}},
	      QColor(0x2a, 0x21, 0x47, 217));
	ridge({{0, 74}, {24, 64}, {44, 72}, {70, 60}, {96, 74}, {120, 66}, {160, 76}}, QColor(0x16, 0x0f, 0x2c));
}

void paintCamera(QPainter &p, const QRectF &r, qreal unit)
{
	// keep 16:9 inside the box, as OBS does (scale to inner bounds)
	QRectF box = r;
	const qreal aspect = 16.0 / 9.0;
	if (box.width() / box.height() > aspect)
		box.setWidth(box.height() * aspect);
	else
		box.setHeight(box.width() / aspect);
	box.moveCenter(r.center());
	const qreal radius = qMax<qreal>(2.0, box.height() * 0.06);
	QPainterPath clip;
	clip.addRoundedRect(box, radius, radius);
	p.save();
	p.setClipPath(clip);
	QLinearGradient g(box.topLeft(), box.bottomRight());
	g.setColorAt(0, QColor(0x4a, 0x50, 0x68));
	g.setColorAt(1, QColor(0x2a, 0x2e, 0x3c));
	p.fillRect(box, g);
	// a person: head and shoulders
	const qreal h = box.height();
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0xc9, 0xa5, 0x8c));
	p.drawEllipse(QPointF(box.center().x(), box.top() + h * 0.43), h * 0.2, h * 0.2);
	p.setBrush(QColor(0x3d, 0x6d, 0x9e));
	p.drawEllipse(QPointF(box.center().x(), box.bottom() + h * 0.18), h * 0.42, h * 0.5);
	p.restore();
	p.setPen(QPen(QColor(0xff, 0x6a, 0x3d), qMax<qreal>(1.0, unit * 3.0)));
	p.setBrush(Qt::NoBrush);
	p.drawRoundedRect(box, radius, radius);
}

void panel(QPainter &p, const QRectF &r, const QColor &c, qreal radius)
{
	p.setPen(Qt::NoPen);
	p.setBrush(c);
	p.drawRoundedRect(r, radius, radius);
}

void paintChat(QPainter &p, const QRectF &r, qreal unit)
{
	panel(p, r, QColor(10, 12, 20, 150), 14 * unit);
	static const QColor names[] = {QColor(0x7f, 0xb0, 0xff), QColor(0x5f, 0xd3, 0xb0), QColor(0xff, 0x9b, 0xd0),
				       QColor(0xff, 0xc4, 0x6b), QColor(0xb8, 0xf2, 0x8a)};
	const qreal line = 26 * unit;
	const qreal gap = 18 * unit;
	qreal y = r.bottom() - 22 * unit - line;
	int i = 0;
	while (y > r.top() + 16 * unit) {
		const qreal x = r.left() + 18 * unit;
		const qreal w = r.width() - 36 * unit;
		p.setBrush(names[i % 5]);
		p.drawRoundedRect(QRectF(x, y, w * 0.26, line * 0.7), 3 * unit, 3 * unit);
		p.setBrush(QColor(255, 255, 255, 120));
		const qreal len = 0.4 + 0.07 * ((i * 7) % 6);
		p.drawRoundedRect(QRectF(x + w * 0.3, y, w * len, line * 0.7), 3 * unit, 3 * unit);
		y -= line + gap;
		++i;
	}
}

void paintGoal(QPainter &p, const QRectF &r, qreal unit)
{
	panel(p, r, QColor(22, 14, 20, 220), 20 * unit);
	const QRectF track(r.left() + 26 * unit, r.bottom() - 44 * unit, r.width() - 52 * unit, 22 * unit);
	panel(p, track, QColor(255, 255, 255, 40), 11 * unit);
	QLinearGradient fill(track.topLeft(), track.topRight());
	fill.setColorAt(0, QColor(0xff, 0x6a, 0x3d));
	fill.setColorAt(1, QColor(0xff, 0xb5, 0x47));
	p.setBrush(fill);
	p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * 0.62, track.height()), 11 * unit,
			  11 * unit);
	p.setBrush(QColor(255, 255, 255, 200));
	p.drawRoundedRect(QRectF(r.left() + 26 * unit, r.top() + 24 * unit, r.width() * 0.45, 24 * unit), 4 * unit,
			  4 * unit);
}

void paintList(QPainter &p, const QRectF &r, qreal unit, int rows, const QColor &accent)
{
	panel(p, r, QColor(22, 14, 20, 205), 20 * unit);
	const qreal row = (r.height() - 36 * unit) / qMax(1, rows);
	for (int i = 0; i < rows; ++i) {
		const qreal y = r.top() + 18 * unit + i * row + row * 0.25;
		p.setBrush(accent);
		p.drawRoundedRect(QRectF(r.left() + 24 * unit, y, 28 * unit, row * 0.5), 3 * unit, 3 * unit);
		p.setBrush(QColor(255, 255, 255, 150));
		p.drawRoundedRect(QRectF(r.left() + 64 * unit, y, (r.width() - 100 * unit) * (0.55 + 0.1 * (i % 3)),
					 row * 0.5),
				  3 * unit, 3 * unit);
	}
}

void paintAlert(QPainter &p, const QRectF &r, qreal unit, const ThumbOptions &o)
{
	p.setPen(QPen(QColor(255, 106, 61, 128), qMax<qreal>(1.0, 2 * unit)));
	p.setBrush(QColor(15, 12, 22, 235));
	p.drawRoundedRect(r, 22 * unit, 22 * unit);
	const qreal icon = r.height() * 0.58;
	const QRectF iconRect(r.left() + 30 * unit, r.center().y() - icon / 2, icon, icon);
	p.drawPixmap(iconRect, foxMark(int(icon), p.device() ? p.device()->devicePixelRatioF() : 1.0), QRectF());
	QFont title = p.font();
	title.setPixelSize(qMax(6, int(40 * unit)));
	title.setBold(true);
	p.setFont(title);
	p.setPen(Qt::white);
	const QRectF text(iconRect.right() + 24 * unit, r.top() + 24 * unit, r.right() - iconRect.right() - 48 * unit,
			  r.height() * 0.45);
	p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, o.alertText);
	QFont sub = title;
	sub.setPixelSize(qMax(5, int(28 * unit)));
	sub.setBold(false);
	p.setFont(sub);
	p.setPen(QColor(0xff, 0xb0, 0x8f));
	p.drawText(QRectF(text.left(), text.bottom(), text.width(), r.height() * 0.35), Qt::AlignLeft | Qt::AlignTop,
		   o.alertSub);
}

} // namespace

ScenePlan samplePlan(SceneTemplate t, bool camera, GameMode game)
{
	PlanInput in;
	in.templates = {t};
	in.camera = camera;
	in.game = game;
	const OverlayKind kinds[] = {OverlayKind::Alerts, OverlayKind::Goal, OverlayKind::Chat, OverlayKind::Events,
				     OverlayKind::Leaderboard};
	for (OverlayKind k : kinds) {
		PlanOverlay o;
		o.id = overlayKindId(k);
		o.kind = k;
		o.hasUrl = true;
		in.overlays.push_back(o);
	}
	const PlanResult r = planScenes(in);
	return r.scenes.empty() ? ScenePlan() : r.scenes.front();
}

void paintScenePlan(QPainter &p, const QRectF &target, const ScenePlan &plan, const ThumbOptions &o)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.setClipRect(target);
	p.fillRect(target, QColor(0x14, 0x1a, 0x2c));
	const qreal unit = target.width() / kRefWidth;
	auto map = [&](const Rect &r) {
		return QRectF(target.left() + r.x * unit, target.top() + r.y * unit, r.w * unit, r.h * unit);
	};
	for (const PlannedPart &part : plan.parts) {
		const QRectF r = map(part.rect);
		switch (part.role) {
		case PartRole::Background: {
			p.fillRect(r, rgb(part.color));
			QRadialGradient glow(QPointF(r.left() + r.width() * 0.3, r.top() + r.height() * 0.8),
					     r.width() * 0.6);
			glow.setColorAt(0, plan.tpl == SceneTemplate::Ending ? QColor(90, 144, 189, 90)
									     : QColor(255, 106, 61, 80));
			glow.setColorAt(1, Qt::transparent);
			p.fillRect(r, glow);
			break;
		}
		case PartRole::Game:
			paintGame(p, r);
			break;
		case PartRole::Camera:
			paintCamera(p, r, unit);
			break;
		case PartRole::Title:
		case PartRole::Subtitle: {
			QFont f = p.font();
			f.setPixelSize(qMax(4, int(part.textSize * unit)));
			f.setBold(true);
			p.setFont(f);
			p.setPen(rgb(part.color));
			p.drawText(r, Qt::AlignCenter, T(QString::fromStdString(part.textKey)));
			break;
		}
		case PartRole::Layers:
			// the streamer's own layers: drawn by their page only
			break;
		case PartRole::Screen: {
			// BluFox's screen in the channel's look (its page draws the real one):
			// a dark picture with soft colour and the scene's name on the left
			p.fillRect(r, QColor(0x0b, 0x10, 0x1e));
			QRadialGradient warm(QPointF(r.left() + r.width() * 0.78, r.top() + r.height() * 0.25),
					     r.width() * 0.45);
			warm.setColorAt(0, QColor(255, 106, 61, 110));
			warm.setColorAt(1, Qt::transparent);
			p.fillRect(r, warm);
			QRadialGradient cool(QPointF(r.left() + r.width() * 0.85, r.top() + r.height() * 0.85),
					     r.width() * 0.4);
			cool.setColorAt(0, QColor(54, 226, 255, 90));
			cool.setColorAt(1, Qt::transparent);
			p.fillRect(r, cool);
			QFont f = p.font();
			f.setPixelSize(qMax(4, int(96 * unit)));
			f.setBold(true);
			p.setFont(f);
			p.setPen(Qt::white);
			p.drawText(map({120, 300, 1200, 140}), Qt::AlignLeft | Qt::AlignVCenter,
				   T(QStringLiteral("Scenes.Title.%1").arg(QString::fromLatin1(templateId(plan.tpl)))));
			break;
		}
		case PartRole::Overlay: {
			if (part.hidden)
				break;
			// where the Studio put it (the page draws exactly there), else the kind's usual place
			const Rect content = part.box.empty() ? placedRect(part, overlayContentRect(part.overlay))
							      : part.box;
			if (content.empty())
				break;
			const QRectF c = map(content);
			switch (part.overlay) {
			case OverlayKind::Chat:
				paintChat(p, c, unit);
				break;
			case OverlayKind::Goal:
				paintGoal(p, c, unit);
				break;
			case OverlayKind::Events:
				paintList(p, part.box.empty() ? map({48, 64, 360, 230}) : c, unit, 4,
					  QColor(0xff, 0xd9, 0xc7));
				break;
			case OverlayKind::Leaderboard:
				paintList(p, part.box.empty() ? map({1296, 72, 560, 330}) : c, unit, 5,
					  QColor(0xff, 0xb5, 0x47));
				break;
			case OverlayKind::Other:
				paintList(p, c, unit, 3, QColor(0xcf, 0xd7, 0xe6));
				break;
			case OverlayKind::Alerts:
				if (o.sample)
					paintAlert(p, part.box.empty() ? map({560, 110, 800, 170}) : c, unit, o);
				break;
			}
			break;
		}
		}
	}
	p.restore();
}

QPixmap scenePixmap(const ScenePlan &plan, int width, qreal dpr, const ThumbOptions &o)
{
	const int height = width * 9 / 16;
	QPixmap pm(QSize(width, height) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	const qreal radius = qMax(4, width / 40);
	QPainterPath clip;
	clip.addRoundedRect(QRectF(0, 0, width, height), radius, radius);
	p.setClipPath(clip);
	paintScenePlan(p, QRectF(0, 0, width, height), plan, o);
	return pm;
}

} // namespace blufox
