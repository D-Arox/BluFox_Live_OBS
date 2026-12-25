// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_widgets.hpp"
#include "i18n.hpp"
#include "widgets.hpp"

#include <QEnterEvent>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

namespace blufox {

namespace {

QColor withAlpha(QColor c, float a)
{
	c.setAlphaF(a);
	return c;
}

QColor toneColor(const ThemeColors &c, HealthTone t)
{
	switch (t) {
	case HealthTone::Ok:
		return c.ok;
	case HealthTone::Warn:
		return c.warn;
	case HealthTone::Bad:
		return c.bad;
	}
	return c.ok;
}

// The dock's font (Inter) at the board's size; 'f' is not used for the
// family so a painted part never falls back to OBS's font.
QFont sized(const QFont &, qreal px, int weight)
{
	return brandFont(px, weight);
}

// The board's preview blue (#6aa8ff) on dark themes, the info blue on light ones.
QColor previewBlue(const ThemeColors &c)
{
	return c.dark ? QColor(0x6a, 0xa8, 0xff) : c.info;
}

} // namespace

QToolButton *makeIconButton(const QString &icon, const QString &name, QWidget *parent, int size)
{
	auto *b = new QToolButton(parent);
	b->setObjectName(QStringLiteral("iconButton"));
	b->setProperty("iconName", icon);
	b->setFixedSize(size, size);
	b->setIconSize(QSize(15, 15));
	b->setCursor(Qt::PointingHandCursor);
	b->setFocusPolicy(Qt::StrongFocus);
	b->setAutoRaise(true);
	keyboardFocusRing(b);
	describe(b, name);
	return b;
}

void setIconButtonIcon(QToolButton *b, const QString &icon, const QColor &color, int px)
{
	b->setProperty("iconName", icon);
	b->setIcon(lineIconSet(icon, color));
	b->setIconSize(QSize(px, px));
}

namespace {

// Qt leaves 4 px between a button's icon and its text; the boards have 7,
// so the icon carries 3 px of air on its right.
constexpr int kIconGap = 3;

QPixmap withGap(const QPixmap &icon, int px, qreal dpr)
{
	QPixmap canvas(qRound((px + kIconGap) * dpr), qRound(px * dpr));
	canvas.setDevicePixelRatio(dpr);
	canvas.fill(Qt::transparent);
	QPainter p(&canvas);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawPixmap(QRectF(0, 0, px, px), icon, QRectF(icon.rect()));
	return canvas;
}

} // namespace

void setButtonIcon(QPushButton *b, const QString &icon, const QColor &color, int px)
{
	const QColor dim(color.red(), color.green(), color.blue(), 110);
	QIcon set;
	for (const qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
		set.addPixmap(withGap(lineIcon(icon, color, px, dpr), px, dpr), QIcon::Normal);
		set.addPixmap(withGap(lineIcon(icon, dim, px, dpr), px, dpr), QIcon::Disabled);
	}
	b->setProperty("iconName", icon);
	b->setIcon(set);
	b->setIconSize(QSize(px + kIconGap, px));
}

void setButtonIcon(QPushButton *b, const QIcon &icon, int px)
{
	QIcon set;
	for (const qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
		const QSize device = QSize(px, px) * dpr;
		set.addPixmap(withGap(icon.pixmap(device), px, dpr), QIcon::Normal);
		set.addPixmap(withGap(icon.pixmap(device, QIcon::Disabled), px, dpr), QIcon::Disabled);
	}
	b->setIcon(set);
	b->setIconSize(QSize(px + kIconGap, px));
}

void styleSwitch(Switch *s, const ThemeColors &c)
{
	s->setColors(c.ember, c.switchOff, c.focus);
	s->setOffLook(c.switchRing, c.switchKnobOff);
	s->setTrackSize(QSize(40, 22));
}

// --- SectionHead -------------------------------------------------------------

SectionHead::SectionHead(const QString &text, QWidget *parent) : QWidget(parent)
{
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(8);
	label_ = makeLabel(text, "sectionLabel", this);
	label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	row->addWidget(label_, 1);
	link_ = new QPushButton(this);
	link_->setObjectName(QStringLiteral("sectionLink"));
	link_->setCursor(Qt::PointingHandCursor);
	link_->setFocusPolicy(Qt::StrongFocus);
	link_->setAutoDefault(false);
	keyboardFocusRing(link_);
	link_->hide();
	connect(link_, &QPushButton::clicked, this, &SectionHead::linkClicked);
	row->addWidget(link_);
}

void SectionHead::setText(const QString &text)
{
	label_->setText(text);
}

void SectionHead::setLink(const QString &text)
{
	link_->setText(text);
	link_->setAccessibleName(text);
	link_->setVisible(!text.isEmpty());
}

// --- DockTabs -----------------------------------------------------------------

DockTabs::DockTabs(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("dockTabs"));
	row_ = new QHBoxLayout(this);
	row_->setContentsMargins(10, 6, 10, 6);
	row_->setSpacing(2);
	setAccessibleName(T("Dock.Tabs"));
}

void DockTabs::addTab(const QString &id, const QString &text)
{
	Tab t;
	t.id = id;
	t.text = text;
	t.button = new QPushButton(this);
	t.button->setObjectName(QStringLiteral("dockTab"));
	t.button->setCheckable(true);
	t.button->setCursor(Qt::PointingHandCursor);
	t.button->setFocusPolicy(Qt::StrongFocus);
	t.button->setAutoDefault(false);
	t.button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	t.button->setToolTip(text);
	keyboardFocusRing(t.button);
	// The name and its count sit together in the middle ("Activity (3)"), as
	// on the boards: two labels in the button, which itself has no text.
	auto *l = new QHBoxLayout(t.button);
	l->setContentsMargins(4, 0, 4, 0);
	l->setSpacing(6);
	l->setSizeConstraint(QLayout::SetNoConstraint);
	t.label = makeLabel(text, "tabText", t.button);
	t.label->setAlignment(Qt::AlignCenter);
	t.label->setAttribute(Qt::WA_TransparentForMouseEvents);
	t.label->setMinimumWidth(1); // gives way to the count when the tab gets narrow
	auto *pill = makeLabel(QString(), "tabBadge", t.button);
	pill->setAlignment(Qt::AlignCenter);
	pill->setAttribute(Qt::WA_TransparentForMouseEvents);
	pill->hide();
	l->addStretch(1);
	l->addWidget(t.label, 0, Qt::AlignVCenter);
	l->addWidget(pill, 0, Qt::AlignVCenter);
	l->addStretch(1);
	row_->addWidget(t.button, 1);
	connect(t.button, &QPushButton::clicked, this, [this, id] {
		setCurrent(id);
		emit chosen(id);
	});
	tabs_.push_back(t);
	updateText(tabs_.back());
}

void DockTabs::updateText(Tab &t)
{
	QLabel *pill = t.button->findChild<QLabel *>(QStringLiteral("tabBadge"));
	pill->setText(t.badge > 99 ? QStringLiteral("99+") : QString::number(t.badge));
	pill->setVisible(t.badge > 0);
	t.button->setAccessibleName(t.badge > 0 ? T("Dock.Tab.WithCount").arg(t.text).arg(t.badge) : t.text);
}

void DockTabs::setCurrent(const QString &id)
{
	current_ = id;
	for (Tab &t : tabs_) {
		const bool on = t.id == id;
		t.button->setChecked(on);
		t.button->setAccessibleDescription(on ? T("Dock.Tab.Current") : QString());
		if (t.label->property("current").toBool() != on) {
			t.label->setProperty("current", on);
			repolish(t.label);
		}
	}
}

void DockTabs::setBadge(const QString &id, int count)
{
	for (Tab &t : tabs_) {
		if (t.id == id && t.badge != count) {
			t.badge = count;
			updateText(t);
		}
	}
}

void DockTabs::setTabVisible(const QString &id, bool visible)
{
	for (Tab &t : tabs_)
		if (t.id == id)
			t.button->setVisible(visible);
}

void DockTabs::applyTheme(const ThemeColors &)
{
	for (Tab &t : tabs_)
		repolish(t.button);
}

// --- SceneTile ----------------------------------------------------------------

SceneTile::SceneTile(QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	setAttribute(Qt::WA_Hover, true);
}

void SceneTile::setScene(const QString &name, int key)
{
	if (name_ == name && key_ == key)
		return;
	name_ = name;
	key_ = key;
	describeSelf();
	update();
}

void SceneTile::setImage(const QImage &image)
{
	image_ = image;
	update();
}

void SceneTile::setState(bool onAir, bool preview)
{
	if (onAir_ == onAir && preview_ == preview)
		return;
	onAir_ = onAir;
	preview_ = preview;
	describeSelf();
	update();
}

void SceneTile::setShowName(bool show)
{
	showName_ = show;
	updateGeometry();
	update();
}

void SceneTile::setColors(const ThemeColors &c)
{
	c_ = c;
	update();
}

void SceneTile::describeSelf()
{
	setAccessibleName(name_);
	QStringList parts;
	if (onAir_)
		parts << T("Scenes.OnAir");
	if (preview_)
		parts << T("Scenes.Preview");
	if (key_ > 0 && key_ <= 9)
		parts << T("Scenes.KeyHint").arg(key_);
	setAccessibleDescription(parts.join(QStringLiteral(", ")));
	setToolTip(key_ > 0 && key_ <= 9 ? T("Scenes.TileTip").arg(name_).arg(key_) : name_);
}

QSize SceneTile::sizeHint() const
{
	return QSize(170, heightForWidth(170));
}

QSize SceneTile::minimumSizeHint() const
{
	return QSize(72, heightForWidth(72));
}

int SceneTile::heightForWidth(int w) const
{
	const int pic = qRound((w - 4) * 9.0 / 16.0) + 4;
	return showName_ ? pic + 6 + fontMetrics().height() + 2 : pic;
}

void SceneTile::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QAbstractButton::focusInEvent(e);
	update();
}

void SceneTile::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QAbstractButton::keyPressEvent(e);
}

void SceneTile::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QAbstractButton::mousePressEvent(e);
}

void SceneTile::enterEvent(QEnterEvent *e)
{
	hover_ = true;
	update();
	QAbstractButton::enterEvent(e);
}

void SceneTile::leaveEvent(QEvent *e)
{
	hover_ = false;
	update();
	QAbstractButton::leaveEvent(e);
}

void SceneTile::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	const int w = width();
	const int picH = qRound((w - 4) * 9.0 / 16.0);
	const QRectF pic(2, 2, w - 4, picH);
	const qreal r = 9;

	QPainterPath clip;
	clip.addRoundedRect(pic, r, r);
	p.save();
	p.setClipPath(clip);
	p.fillRect(pic, c_.dark ? QColor(0x14, 0x1a, 0x26) : c_.base.darker(110));
	if (!image_.isNull()) {
		const QSizeF src = image_.size();
		const qreal scale = qMax(pic.width() / src.width(), pic.height() / src.height());
		const QSizeF drawn = src * scale;
		const QRectF target(pic.center().x() - drawn.width() / 2, pic.center().y() - drawn.height() / 2,
				    drawn.width(), drawn.height());
		p.drawImage(target, image_);
	} else {
		p.setPen(c_.text3);
		p.setFont(sized(font(), 12, 600));
		p.drawText(pic.adjusted(8, 8, -8, -8), Qt::AlignLeft | Qt::AlignBottom | Qt::TextWordWrap, name_);
	}
	if (hover_ && !onAir_)
		p.fillRect(pic, QColor(255, 255, 255, 18));
	if (isDown())
		p.fillRect(pic, QColor(0, 0, 0, 40));
	p.restore();

	// The ring: coral on air, blue in preview, a hairline otherwise.
	QColor ring = withAlpha(c_.text, 0.12f);
	qreal ringW = 1;
	if (onAir_) {
		ring = c_.ember;
		ringW = 2;
	} else if (preview_) {
		ring = previewBlue(c_);
		ringW = 2;
	}
	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(ring, ringW));
	p.drawRoundedRect(pic.adjusted(ringW / 2 - 1, ringW / 2 - 1, 1 - ringW / 2, 1 - ringW / 2), r + 1, r + 1);
	if (keyFocus_.shows(this)) {
		p.setPen(QPen(c_.focus, 2, Qt::DashLine));
		p.drawRoundedRect(pic.adjusted(-1, -1, 1, 1), r + 2, r + 2);
	}

	// "On air" / "Preview" tag at the top left.
	const QString tag = onAir_ ? T("Scenes.OnAir") : (preview_ ? T("Scenes.Preview") : QString());
	const QFont small = sized(font(), 10.5, 700);
	if (!tag.isEmpty()) {
		p.setFont(small);
		const QFontMetrics fm(small);
		const QRectF t(pic.left() + 6, pic.top() + 6, fm.horizontalAdvance(tag) + 14, fm.height() + 4);
		p.setPen(Qt::NoPen);
		p.setBrush(onAir_ ? c_.ember : previewBlue(c_));
		p.drawRoundedRect(t, 6, 6);
		p.setPen(onAir_ ? QColor(Qt::white) : QColor(0x08, 0x14, 0x2b));
		p.drawText(t, Qt::AlignCenter, tag);
	}
	// The number key at the top right.
	if (key_ > 0 && key_ <= 9) {
		const QRectF k(pic.right() - 26, pic.top() + 6, 20, 20);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 140));
		p.drawRoundedRect(k, 5, 5);
		p.setPen(Qt::white);
		p.setFont(sized(font(), 11, 700));
		p.drawText(k, Qt::AlignCenter, QString::number(key_));
	}
	if (showName_) {
		p.setPen(onAir_ ? c_.text : c_.text2);
		p.setFont(sized(font(), 12.5, onAir_ ? 650 : 500));
		const QRect nameRect(2, int(pic.bottom()) + 6, w - 4, fontMetrics().height() + 2);
		p.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
			   QFontMetrics(p.font()).elidedText(name_, Qt::ElideRight, nameRect.width()));
	}
}

// --- ActionTile ---------------------------------------------------------------

ActionTile::ActionTile(QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setAttribute(Qt::WA_Hover, true);
}

void ActionTile::set(const QString &icon, const QString &name, const QString &note, const QString &hotkey)
{
	icon_ = icon;
	name_ = name;
	note_ = note;
	hotkey_ = hotkey;
	setAccessibleName(name);
	QStringList d;
	if (!note.isEmpty())
		d << note;
	if (!hotkey.isEmpty())
		d << T("Actions.HotkeyIs").arg(hotkey);
	setAccessibleDescription(d.join(QStringLiteral(", ")));
	setToolTip(hotkey.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, hotkey));
	update();
}

void ActionTile::setEditing(bool editing)
{
	editing_ = editing;
	update();
}

void ActionTile::setSelected(bool selected)
{
	selected_ = selected;
	update();
}

void ActionTile::setActive(bool active)
{
	if (active_ == active)
		return;
	active_ = active;
	update();
}

void ActionTile::setColors(const ThemeColors &c)
{
	c_ = c;
	update();
}

void ActionTile::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QAbstractButton::focusInEvent(e);
	update();
}

void ActionTile::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QAbstractButton::keyPressEvent(e);
}

void ActionTile::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QAbstractButton::mousePressEvent(e);
}

void ActionTile::enterEvent(QEnterEvent *e)
{
	hover_ = true;
	update();
	QAbstractButton::enterEvent(e);
}

void ActionTile::leaveEvent(QEvent *e)
{
	hover_ = false;
	update();
	QAbstractButton::leaveEvent(e);
}

void ActionTile::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
	QColor fill = c_.base;
	if (active_)
		fill = withAlpha(c_.ember, 0.14f);
	else if (isDown())
		fill = c_.background;
	else if (hover_ && isEnabled())
		fill = c_.raised;
	p.setBrush(fill);
	QPen border(active_ ? withAlpha(c_.ember, 0.55f) : c_.line, 1);
	if (editing_) {
		border.setStyle(Qt::DashLine);
		border.setColor(c_.buttonBorder);
	}
	p.setPen(border);
	p.drawRoundedRect(box, 12, 12);
	if (selected_) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(c_.ember, 2));
		p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
	}
	if (keyFocus_.shows(this)) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(c_.focus, 2, Qt::DashLine));
		p.drawRoundedRect(box.adjusted(-0.5, -0.5, 0.5, 0.5), 13, 13);
	}
	const qreal dpr = devicePixelRatioF();
	const QColor text = isEnabled() ? (active_ ? c_.emberText : c_.text) : c_.text3;
	if (name_.isEmpty()) {
		// Icon only (the slim strip).
		p.drawPixmap(QPointF(box.center().x() - 8.5, box.center().y() - 8.5), lineIcon(icon_, text, 17, dpr));
		return;
	}
	const bool hasSub = !note_.isEmpty() || (!hotkey_.isEmpty() && !editing_);
	const QFont nameFont = sized(font(), 12, 600);
	const QFontMetrics nfm(nameFont);
	const int subH = hasSub ? 15 : 0;
	const int total = 19 + 5 + nfm.height() + (hasSub ? 3 + subH : 0);
	int y = int(box.center().y() - total / 2.0);
	const QPixmap icon = lineIcon(icon_, text, 19, dpr);
	p.drawPixmap(QPointF(box.center().x() - 9.5, y), icon);
	y += 19 + 5;
	p.setFont(nameFont);
	p.setPen(text);
	const QRect nameRect(int(box.left()) + 4, y, int(box.width()) - 8, nfm.height());
	p.drawText(nameRect, Qt::AlignHCenter | Qt::AlignVCenter,
		   nfm.elidedText(name_, Qt::ElideRight, nameRect.width()));
	y += nfm.height() + 3;
	if (hasSub) {
		const QFont subFont = sized(font(), 10.5, 600);
		const QFontMetrics sfm(subFont);
		const QString hk = editing_ ? QString() : hotkey_;
		const int gap = (!note_.isEmpty() && !hk.isEmpty()) ? 6 : 0;
		const int nw = note_.isEmpty() ? 0 : sfm.horizontalAdvance(note_);
		const int hw = hk.isEmpty() ? 0 : sfm.horizontalAdvance(hk);
		int x = int(box.center().x() - (nw + gap + hw) / 2.0);
		p.setFont(subFont);
		if (!note_.isEmpty()) {
			p.setPen(c_.warn);
			p.drawText(QRect(x, y, nw + 1, subH), Qt::AlignLeft | Qt::AlignVCenter, note_);
			x += nw + gap;
		}
		if (!hk.isEmpty()) {
			p.setPen(c_.text3);
			p.drawText(QRect(x, y, hw + 1, subH), Qt::AlignLeft | Qt::AlignVCenter, hk);
		}
	}
	if (editing_)
		p.drawPixmap(QPointF(box.right() - 18, box.top() + 6),
			     lineIcon(QStringLiteral("move"), c_.text3, 12, dpr));
}

// --- HealthStrip --------------------------------------------------------------

HealthStrip::HealthStrip(QWidget *parent) : QAbstractButton(parent)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	describe(this, T("Health.Strip"), T("Health.Strip.Tip"));
}

void HealthStrip::setItems(const std::vector<Item> &items)
{
	items_ = items;
	QStringList parts;
	for (const Item &i : items)
		parts << QStringLiteral("%1 %2").arg(i.label, i.value);
	setAccessibleDescription(parts.join(QStringLiteral(", ")));
	updateGeometry();
	update();
}

void HealthStrip::setColors(const ThemeColors &c)
{
	c_ = c;
	update();
}

int HealthStrip::layoutItems(int w, std::vector<QRect> *rects) const
{
	const QFont f = sized(font(), 12, 400);
	const QFont b = sized(font(), 12, 600);
	const QFontMetrics fm(f), bm(b);
	const int padX = 12, padY = 9, gapX = 12, gapY = 6, lineH = qMax(fm.height(), bm.height());
	const int right = w - padX - 14; // room for the chevron
	int x = padX, y = padY;
	for (const Item &i : items_) {
		const int iw = 7 + 5 + fm.horizontalAdvance(i.label) + 5 + bm.horizontalAdvance(i.value);
		if (x > padX && x + iw > right) {
			x = padX;
			y += lineH + gapY;
		}
		if (rects)
			rects->push_back(QRect(x, y, iw, lineH));
		x += iw + gapX;
	}
	return y + lineH + padY;
}

QSize HealthStrip::sizeHint() const
{
	return QSize(300, heightForWidth(300));
}

QSize HealthStrip::minimumSizeHint() const
{
	return QSize(120, heightForWidth(120));
}

int HealthStrip::heightForWidth(int w) const
{
	return layoutItems(w, nullptr);
}

void HealthStrip::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QAbstractButton::focusInEvent(e);
	update();
}

void HealthStrip::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QAbstractButton::keyPressEvent(e);
}

void HealthStrip::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QAbstractButton::mousePressEvent(e);
}

void HealthStrip::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	p.setBrush(underMouse() ? c_.raised : c_.base);
	p.setPen(QPen(c_.line, 1));
	p.drawRoundedRect(box, 10, 10);
	if (keyFocus_.shows(this)) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(c_.focus, 2, Qt::DashLine));
		p.drawRoundedRect(box, 10, 10);
	}
	std::vector<QRect> rects;
	layoutItems(width(), &rects);
	const QFont f = sized(font(), 12, 400);
	const QFont b = sized(font(), 12, 600);
	const QFontMetrics fm(f);
	for (size_t i = 0; i < items_.size() && i < rects.size(); ++i) {
		const QRect r = rects[i];
		p.setPen(Qt::NoPen);
		p.setBrush(toneColor(c_, items_[i].tone));
		p.drawEllipse(QRectF(r.left(), r.center().y() - 3.0, 7, 7));
		int x = r.left() + 12;
		p.setFont(f);
		p.setPen(c_.text2);
		const int lw = fm.horizontalAdvance(items_[i].label);
		p.drawText(QRect(x, r.top(), lw + 1, r.height()), Qt::AlignLeft | Qt::AlignVCenter, items_[i].label);
		x += lw + 5;
		p.setFont(b);
		p.setPen(c_.text);
		p.drawText(QRect(x, r.top(), r.right() - x + 2, r.height()), Qt::AlignLeft | Qt::AlignVCenter,
			   items_[i].value);
	}
	const QPixmap chev = lineIcon(QStringLiteral("chev"), c_.text3, 12, devicePixelRatioF());
	p.drawPixmap(QPointF(box.right() - 20, box.bottom() - 21), chev);
}

// --- EventRow -----------------------------------------------------------------

EventRow::EventRow(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("eventRow"));
	setAttribute(Qt::WA_Hover, true);
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(0, 7, 0, 7);
	row->setSpacing(10);
	icon_ = new QLabel(this);
	icon_->setFixedSize(34, 34);
	row->addWidget(icon_, 0, Qt::AlignVCenter);
	auto *col = new QVBoxLayout();
	col->setSpacing(0);
	title_ = makeLabel(QString(), "eventTitle", this);
	title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	detail_ = makeLabel(QString(), "eventDetail", this);
	detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	col->addWidget(title_);
	col->addWidget(detail_);
	row->addLayout(col, 1);
	when_ = makeLabel(QString(), "eventWhen", this);
	row->addWidget(when_, 0, Qt::AlignVCenter);
	actions_ = new QWidget(this);
	actionsRow_ = new QHBoxLayout(actions_);
	actionsRow_->setContentsMargins(0, 0, 0, 0);
	actionsRow_->setSpacing(2);
	actions_->hide();
	row->addWidget(actions_, 0, Qt::AlignVCenter);
}

void EventRow::set(const QString &icon, const QColor &tint, Platform platform, bool hasPlatform, const QString &title,
		   const QString &detail, const QString &when)
{
	const qreal dpr = devicePixelRatioF();
	QPixmap pm(QSize(34, 34) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	{
		QPainter p(&pm);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(withAlpha(tint, 0.14f));
		p.drawRoundedRect(QRectF(0, 0, 30, 30), 9, 9);
		p.drawPixmap(QPointF(8, 8), lineIcon(icon, tint, 14, dpr));
		if (hasPlatform) {
			// The platform's mark at the bottom right, cut out of the page.
			p.setBrush(c_.background);
			p.drawRoundedRect(QRectF(18, 18, 16, 16), 5, 5);
			p.drawPixmap(QPointF(19, 19), platformTile(platform, 14, dpr));
		}
	}
	icon_->setPixmap(pm);
	title_->setText(title);
	title_->setToolTip(title);
	detail_->setText(detail);
	detail_->setVisible(!detail.isEmpty());
	when_->setText(when);
	setAccessibleName(QStringList({title, detail, when}).join(QStringLiteral(", ")));
}

void EventRow::setActions(const std::vector<Action> &actions, const ThemeColors &c)
{
	clearLayout(actionsRow_);
	for (const Action &a : actions) {
		QToolButton *b = makeIconButton(a.icon, a.name, actions_, 28);
		setIconButtonIcon(b, a.icon, c.text2, 14);
		b->installEventFilter(this);
		auto run = a.run;
		connect(b, &QToolButton::clicked, this, [run] {
			const std::function<void()> fn = run; // the list may be rebuilt by the action
			if (fn)
				fn();
		});
		actionsRow_->addWidget(b);
	}
	showActions(underMouse() || isAncestorOf(focusWidget()));
}

void EventRow::setColors(const ThemeColors &c)
{
	c_ = c;
}

void EventRow::showActions(bool show)
{
	const bool has = actionsRow_->count() > 0;
	actions_->setVisible(show && has);
	when_->setVisible(!(show && has) && !when_->text().isEmpty());
}

bool EventRow::event(QEvent *e)
{
	switch (e->type()) {
	case QEvent::HoverEnter:
		showActions(true);
		break;
	case QEvent::HoverLeave:
		showActions(isAncestorOf(focusWidget()));
		break;
	default:
		break;
	}
	return QFrame::event(e);
}

bool EventRow::eventFilter(QObject *o, QEvent *e)
{
	if (e->type() == QEvent::FocusIn)
		showActions(true);
	else if (e->type() == QEvent::FocusOut)
		showActions(underMouse());
	return QFrame::eventFilter(o, e);
}

// --- InfoLine -----------------------------------------------------------------

QPixmap boxArtPixmap(const QImage &art, const QString &fallback, int width, qreal dpr, const ThemeColors &c)
{
	const int height = qRound(width * 4.0 / 3.0);
	QPixmap pm(QSize(width, height) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	const QRectF r(0.5, 0.5, width - 1, height - 1);
	QPainterPath clip;
	clip.addRoundedRect(r, 6, 6);
	p.setClipPath(clip);
	if (!art.isNull()) {
		p.drawImage(r, art);
	} else {
		// No art (yet): the board's coral tile with the first letter.
		p.fillRect(r, QColor(0xd9, 0x36, 0x3e));
		p.setPen(Qt::white);
		QFont f = p.font();
		f.setPixelSize(qMax(10, width / 2));
		f.setBold(true);
		p.setFont(f);
		p.drawText(r, Qt::AlignCenter, fallback.isEmpty() ? QStringLiteral("·") : fallback.left(1).toUpper());
	}
	p.setClipping(false);
	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(withAlpha(c.text, 0.14f), 1));
	p.drawRoundedRect(r, 6, 6);
	return pm;
}

InfoLine::InfoLine(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("infoLine"));
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(12, 10, 8, 10);
	row->setSpacing(10);
	art_ = new QLabel(this);
	art_->setFixedSize(36, 48);
	row->addWidget(art_, 0, Qt::AlignVCenter);
	auto *col = new QVBoxLayout();
	col->setSpacing(3);
	title_ = makeLabel(QString(), "infoTitle", this);
	title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	col->addWidget(title_);
	auto *metaRow = new QHBoxLayout();
	metaRow->setSpacing(6);
	meta_ = makeLabel(QString(), "infoMeta", this);
	meta_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	meta_->setMinimumWidth(1);
	metaRow->addWidget(meta_, 0);
	marks_ = new QHBoxLayout();
	marks_->setSpacing(4);
	metaRow->addLayout(marks_);
	metaRow->addStretch(1);
	col->addLayout(metaRow);
	row->addLayout(col, 1);
	edit_ = makeIconButton(QStringLiteral("pencil"), T("Info.Edit"), this);
	connect(edit_, &QToolButton::clicked, this, &InfoLine::editClicked);
	row->addWidget(edit_, 0, Qt::AlignVCenter);
}

void InfoLine::set(const QString &title, const QString &meta, const QImage &boxArt,
		   const std::vector<Platform> &platforms)
{
	title_->setText(title);
	title_->setToolTip(title);
	meta_->setText(meta);
	meta_->setVisible(!meta.isEmpty());
	boxArt_ = boxArt;
	platforms_ = platforms;
	const qreal dpr = devicePixelRatioF();
	art_->setPixmap(boxArtPixmap(boxArt, meta.isEmpty() ? title : meta, 36, dpr, c_));
	clearLayout(marks_);
	QStringList names;
	for (const Platform p : platforms) {
		auto *l = new QLabel(this);
		l->setFixedSize(16, 16);
		l->setPixmap(platformTile(p, 16, dpr));
		l->setToolTip(platformName(p));
		names << platformName(p);
		marks_->addWidget(l);
	}
	setAccessibleName(QStringList({title, meta, names.join(QStringLiteral(", "))}).join(QStringLiteral(". ")));
}

void InfoLine::setColors(const ThemeColors &c)
{
	c_ = c;
	setIconButtonIcon(edit_, QStringLiteral("pencil"), c.text2);
}

// --- StatCard -----------------------------------------------------------------

StatCard::StatCard(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("statCard"));
	auto *col = new QVBoxLayout(this);
	col->setContentsMargins(12, 12, 12, 12);
	col->setSpacing(2);
	value_ = makeLabel(QString(), "statValue", this);
	label_ = makeLabel(QString(), "statLabel", this, true);
	label_->setTextFormat(Qt::RichText);
	col->addWidget(value_);
	col->addWidget(label_);
}

void StatCard::set(const QString &value, const QString &label, const QString &change)
{
	value_->setText(value);
	label_->setText(change.isEmpty() ? label.toHtmlEscaped()
					 : QStringLiteral("%1 · <span style=\"font-weight:600\">%2</span>")
						   .arg(label.toHtmlEscaped(), change.toHtmlEscaped()));
	setAccessibleName(QStringList({value, label, change}).join(QStringLiteral(" ")).trimmed());
}

// --- FilterPills --------------------------------------------------------------

FilterPills::FilterPills(QWidget *parent) : QWidget(parent)
{
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(6);
	row->addStretch(1);
}

void FilterPills::addPill(const QString &id, const QString &text)
{
	auto *b = new QPushButton(text, this);
	b->setObjectName(QStringLiteral("pill"));
	b->setCheckable(true);
	b->setCursor(Qt::PointingHandCursor);
	b->setFocusPolicy(Qt::StrongFocus);
	b->setAutoDefault(false);
	keyboardFocusRing(b);
	auto *row = static_cast<QHBoxLayout *>(layout());
	row->insertWidget(row->count() - 1, b);
	pills_.push_back({id, b});
	connect(b, &QPushButton::clicked, this, [this, id] {
		setCurrent(id);
		emit chosen(id);
	});
	if (current_.isEmpty())
		setCurrent(id);
}

void FilterPills::setCurrent(const QString &id)
{
	current_ = id;
	for (auto &p : pills_)
		p.second->setChecked(p.first == id);
}

// --- Segmented ----------------------------------------------------------------

Segmented::Segmented(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("segmented"));
	row_ = new QHBoxLayout(this);
	row_->setContentsMargins(0, 0, 0, 0);
	row_->setSpacing(6);
}

void Segmented::setItems(const QStringList &ids, const QStringList &texts)
{
	for (auto &i : items_)
		i.second->deleteLater();
	items_.clear();
	for (int i = 0; i < ids.size(); ++i) {
		const QString id = ids[i];
		auto *b = new QPushButton(i < texts.size() ? texts[i] : id, this);
		b->setObjectName(QStringLiteral("segment"));
		b->setProperty("tinted", tinted_);
		b->setCheckable(true);
		b->setCursor(Qt::PointingHandCursor);
		b->setFocusPolicy(Qt::StrongFocus);
		b->setAutoDefault(false);
		b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		keyboardFocusRing(b);
		row_->addWidget(b, 1);
		items_.push_back({id, b});
		connect(b, &QPushButton::clicked, this, [this, id] {
			setCurrent(id);
			emit chosen(id);
		});
	}
	setCurrent(current_);
}

void Segmented::setCurrent(const QString &id)
{
	current_ = id;
	for (auto &i : items_)
		i.second->setChecked(i.first == id);
}

void Segmented::setTinted(bool tinted)
{
	tinted_ = tinted;
	for (auto &i : items_) {
		i.second->setProperty("tinted", tinted);
		repolish(i.second);
	}
}

} // namespace blufox
