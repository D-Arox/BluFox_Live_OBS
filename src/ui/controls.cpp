// SPDX-License-Identifier: GPL-2.0-or-later
#include "controls.hpp"

#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QFontMetrics>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionButton>

namespace blufox {

QPushButton *makeButton(const QString &text, const char *kind, int h, QWidget *parent, const QString &icon)
{
	auto *b = new QPushButton(text, parent);
	b->setProperty("kind", QString::fromLatin1(kind));
	b->setProperty("h", QString::number(h));
	b->setFocusPolicy(Qt::StrongFocus);
	b->setCursor(Qt::PointingHandCursor);
	b->setAutoDefault(false);
	keyboardFocusRing(b);
	if (!icon.isEmpty())
		b->setProperty("iconName", icon);
	b->setAccessibleName(text);
	return b;
}

void setButtonKind(QPushButton *b, const char *kind)
{
	if (b->property("kind").toString() == QLatin1String(kind))
		return;
	b->setProperty("kind", QString::fromLatin1(kind));
	repolish(b);
}

void setTone(QWidget *w, const char *tone)
{
	if (w->property("tone").toString() == QLatin1String(tone))
		return;
	w->setProperty("tone", QString::fromLatin1(tone));
	repolish(w);
}

QLabel *makeLabel(const QString &text, const char *objectName, QWidget *parent, bool wrap)
{
	auto *l = new QLabel(text, parent);
	l->setObjectName(QString::fromLatin1(objectName));
	l->setTextFormat(Qt::PlainText);
	l->setWordWrap(wrap);
	if (wrap)
		l->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
	return l;
}

void clearLayout(QLayout *layout)
{
	while (QLayoutItem *child = layout->takeAt(0)) {
		if (QWidget *w = child->widget()) {
			w->hide();
			w->deleteLater();
		}
		if (QLayout *l = child->layout())
			clearLayout(l);
		delete child;
	}
}

// ---------------------------------------------------------------------------

void KeyboardFocus::focusIn(const QWidget *w, const QFocusEvent *e)
{
	switch (e->reason()) {
	case Qt::TabFocusReason:
	case Qt::BacktabFocusReason:
	case Qt::ShortcutFocusReason:
		on_ = true;
		break;
	case Qt::MouseFocusReason:
		on_ = false;
		break;
	case Qt::ActiveWindowFocusReason:
	case Qt::PopupFocusReason:
		break; // the window or a menu came back: as it was
	default:
		// Moved from code: Qt marks a window whose focus last moved by keyboard.
		on_ = w->window() && w->window()->testAttribute(Qt::WA_KeyboardFocusChange);
		break;
	}
}

namespace {

class KeyboardFocusRing : public QObject {
public:
	explicit KeyboardFocusRing(QWidget *w) : QObject(w), w_(w) {}

protected:
	bool eventFilter(QObject *o, QEvent *e) override
	{
		if (o != w_)
			return false;
		switch (e->type()) {
		case QEvent::FocusIn:
			keyFocus_.focusIn(w_, static_cast<QFocusEvent *>(e));
			sync();
			break;
		case QEvent::FocusOut:
			sync();
			break;
		case QEvent::KeyPress:
			keyFocus_.keyPressed();
			sync();
			break;
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
			keyFocus_.mousePressed();
			sync();
			break;
		default:
			break;
		}
		return false;
	}

private:
	void sync()
	{
		const bool ring = keyFocus_.shows(w_);
		if (w_->property("keyFocus").toBool() == ring)
			return;
		w_->setProperty("keyFocus", ring);
		repolish(w_);
	}

	QWidget *w_;
	KeyboardFocus keyFocus_;
};

} // namespace

void keyboardFocusRing(QWidget *w)
{
	w->setProperty("keyFocus", false);
	w->installEventFilter(new KeyboardFocusRing(w));
}

// ---------------------------------------------------------------------------

Switch::Switch(QWidget *parent) : QCheckBox(parent)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	anim_.setDuration(150);
	anim_.setEasingCurve(QEasingCurve::OutCubic);
	connect(&anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		pos_ = v.toReal();
		update();
	});
}

void Switch::setColors(const QColor &on, const QColor &off, const QColor &focus)
{
	on_ = on;
	off_ = off;
	focus_ = focus;
	update();
}

void Switch::setOffLook(const QColor &ring, const QColor &knob)
{
	ring_ = ring;
	knobOff_ = knob.isValid() ? knob : QColor(Qt::white);
	update();
}

void Switch::setTrackSize(const QSize &size)
{
	track_ = size;
	updateGeometry();
	update();
}

void Switch::nextCheckState()
{
	QCheckBox::nextCheckState();
}

void Switch::checkStateSet()
{
	QCheckBox::checkStateSet();
	const qreal target = isChecked() ? 1.0 : 0.0;
	if (!isVisible() || reducedMotion()) {
		anim_.stop();
		pos_ = target;
		update();
		return;
	}
	anim_.stop();
	anim_.setStartValue(pos_);
	anim_.setEndValue(target);
	anim_.start();
}

void Switch::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QCheckBox::focusInEvent(e);
	update();
}

void Switch::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QCheckBox::keyPressEvent(e);
}

void Switch::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QCheckBox::mousePressEvent(e);
}

void Switch::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF track(2, 2, track_.width(), track_.height());
	const qreal radius = track.height() / 2.0;
	if (keyFocus_.shows(this)) {
		p.setPen(QPen(focus_, 2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5), radius + 1.5, radius + 1.5);
	}
	const auto blend = [](const QColor &a, const QColor &b, qreal t) {
		const float f = static_cast<float>(t);
		return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
					a.greenF() + (b.greenF() - a.greenF()) * f,
					a.blueF() + (b.blueF() - a.blueF()) * f);
	};
	QColor fill = pos_ > 0.0 ? blend(off_, on_, pos_) : off_;
	QColor knob = pos_ > 0.0 ? blend(knobOff_, QColor(Qt::white), pos_) : knobOff_;
	if (!isEnabled()) {
		fill.setAlphaF(0.5f);
		knob.setAlphaF(0.6f);
	}
	p.setBrush(fill);
	if (ring_.isValid() && pos_ < 1.0) {
		QColor ring = ring_;
		ring.setAlphaF(static_cast<float>(ring_.alphaF() * (1.0 - pos_)));
		p.setPen(QPen(ring, 1));
		p.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5, radius - 0.5);
	} else {
		p.setPen(Qt::NoPen);
		p.drawRoundedRect(track, radius, radius);
	}
	const qreal knobSize = track.height() - 6;
	const qreal x = track.left() + 3 + (track.width() - knobSize - 6) * pos_;
	p.setPen(Qt::NoPen);
	p.setBrush(knob);
	p.drawEllipse(QRectF(x, track.top() + 3, knobSize, knobSize));
}

// ---------------------------------------------------------------------------

Spinner::Spinner(int px, QWidget *parent) : QWidget(parent), px_(px)
{
	setFixedSize(px, px);
	setAttribute(Qt::WA_TransparentForMouseEvents);
	timer_.setInterval(33); // one turn per second
	connect(&timer_, &QTimer::timeout, this, [this] {
		angle_ = (angle_ + 12) % 360;
		update();
	});
}

void Spinner::setColor(const QColor &c)
{
	color_ = c;
	update();
}

void Spinner::showEvent(QShowEvent *)
{
	if (!reducedMotion())
		timer_.start();
}

void Spinner::hideEvent(QHideEvent *)
{
	timer_.stop();
}

void Spinner::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const qreal w = px_ / 12.0 * 1.6;
	QPen pen(color_, w);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	const QRectF r = QRectF(rect()).adjusted(w, w, -w, -w);
	p.drawArc(r, (90 - angle_) * 16, -270 * 16);
}

// ---------------------------------------------------------------------------

Dot::Dot(int px, QWidget *parent) : QWidget(parent), px_(px)
{
	setFixedSize(px, px);
	setAttribute(Qt::WA_TransparentForMouseEvents);
}

void Dot::setColor(const QColor &c)
{
	color_ = c;
	update();
}

void Dot::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(color_);
	p.drawEllipse(QRectF(rect()));
}

// ---------------------------------------------------------------------------

StatusWord::StatusWord(QWidget *parent) : QWidget(parent)
{
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(7);
	dot_ = new Dot(9, this);
	spinner_ = new Spinner(15, this);
	spinner_->hide();
	word_ = makeLabel(QString(), "statusWord", this);
	row->addWidget(dot_, 0, Qt::AlignVCenter);
	row->addWidget(spinner_, 0, Qt::AlignVCenter);
	row->addWidget(word_);
}

void StatusWord::set(const QString &word, const char *tone, const QColor &color, bool spin)
{
	word_->setText(word);
	setTone(word_, tone);
	dot_->setColor(color);
	spinner_->setColor(color);
	dot_->setVisible(!spin);
	spinner_->setVisible(spin);
	setAccessibleName(word);
}

// ---------------------------------------------------------------------------

PlatformRow::PlatformRow(int minHeight, QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("platformRow"));
	setMinimumHeight(minHeight);
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(14, 8, 14, 8);
	row->setSpacing(12);
	logo_ = new QLabel(this);
	logo_->setFixedSize(32, 32);
	row->addWidget(logo_, 0, Qt::AlignVCenter);
	auto *text = new QVBoxLayout();
	text->setSpacing(2);
	name_ = makeLabel(QString(), "platformName", this);
	name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	name_->setMinimumWidth(40);
	text->addWidget(name_);
	subRow_ = new QWidget(this);
	auto *subLayout = new QHBoxLayout(subRow_);
	subLayout->setContentsMargins(0, 0, 0, 0);
	subLayout->setSpacing(6);
	subSpinner_ = new Spinner(14, subRow_);
	subSpinner_->hide();
	sub_ = makeLabel(QString(), "platformSub", subRow_);
	sub_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	subLayout->addWidget(subSpinner_, 0, Qt::AlignVCenter);
	subLayout->addWidget(sub_, 1);
	subRow_->hide();
	text->addWidget(subRow_);
	row->addLayout(text, 1);
	right_ = new QHBoxLayout();
	right_->setSpacing(10);
	row->addLayout(right_);
}

void PlatformRow::setPlatform(Platform p, const QString &name)
{
	platform_ = p;
	logo_->setPixmap(platformTile(p, 32, devicePixelRatioF()));
	name_->setText(name);
	// Long names (a custom server, a 25-character channel) are cut with an
	// ellipsis by the layout; the full name is in the tooltip.
	name_->setToolTip(name);
}

void PlatformRow::setSub(const QString &text, const char *tone, bool spin, const QColor &spinColor)
{
	sub_->setText(text);
	sub_->setToolTip(text);
	setTone(sub_, tone);
	subSpinner_->setVisible(spin);
	if (spin)
		subSpinner_->setColor(spinColor);
	subRow_->setVisible(!text.isEmpty());
}

void PlatformRow::setSubWraps(bool wrap)
{
	sub_->setWordWrap(wrap);
}

void PlatformRow::setLast(bool last)
{
	if (property("last").toBool() == last)
		return;
	setProperty("last", last);
	repolish(this);
}

void PlatformRow::setConfirming(bool on)
{
	setProperty("confirm", on);
	repolish(this);
}

void PlatformRow::clearRight()
{
	clearLayout(right_);
}

// ---------------------------------------------------------------------------

Notice::Notice(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("notice"));
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(14, 12, 14, 12);
	outer->setSpacing(10);
	auto *top = new QHBoxLayout();
	top->setSpacing(10);
	icon_ = new QLabel(this);
	icon_->setFixedSize(18, 18);
	top->addWidget(icon_, 0, Qt::AlignTop);
	auto *texts = new QVBoxLayout();
	texts->setSpacing(4);
	title_ = makeLabel(QString(), "noticeTitle", this, true);
	text_ = makeLabel(QString(), "noticeText", this, true);
	texts->addWidget(title_);
	texts->addWidget(text_);
	top->addLayout(texts, 1);
	outer->addLayout(top);
	extra_ = new QWidget(this);
	auto *extraLayout = new QVBoxLayout(extra_);
	extraLayout->setContentsMargins(0, 0, 0, 0);
	extra_->hide();
	outer->addWidget(extra_);
	actionsHost_ = new QWidget(this);
	// The buttons never make the notice wider than its column: when they
	// don't fit side by side they stack (fitActions).
	actionsHost_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	actions_ = new QHBoxLayout(actionsHost_);
	actions_->setContentsMargins(0, 0, 0, 0);
	actions_->setSpacing(6);
	outer->addWidget(actionsHost_);
}

void Notice::set(const char *kind, const QString &title, const QString &text, const ThemeColors &c)
{
	setProperty("kind", QString::fromLatin1(kind));
	repolish(this);
	const QString k = QString::fromLatin1(kind);
	const QColor color = k == QLatin1String("warn") ? c.warn : (k == QLatin1String("ok") ? c.ok : c.info);
	const QString icon = k == QLatin1String("warn")
				     ? QStringLiteral("warn")
				     : (k == QLatin1String("ok") ? QStringLiteral("check") : QStringLiteral("info"));
	icon_->setPixmap(lineIcon(icon, color, 18, devicePixelRatioF()));
	title_->setText(title);
	text_->setText(text);
	text_->setVisible(!text.isEmpty());
	// Warnings are announced; other notes are polite status.
	setAccessibleName(title);
	setAccessibleDescription(text);
}

void Notice::clearActions()
{
	clearLayout(actions_);
}

bool Notice::event(QEvent *e)
{
	if (e->type() == QEvent::LayoutRequest)
		fitActions();
	return QFrame::event(e);
}

void Notice::resizeEvent(QResizeEvent *e)
{
	QFrame::resizeEvent(e);
	fitActions();
}

void Notice::fitActions()
{
	int need = 0;
	int count = 0;
	for (int i = 0; i < actions_->count(); ++i) {
		QWidget *w = actions_->itemAt(i)->widget();
		if (!w || w->isHidden())
			continue;
		need += w->sizeHint().width();
		++count;
	}
	need += actions_->spacing() * qMax(0, count - 1);
	const QMargins m = layout()->contentsMargins();
	const int room = contentsRect().width() - m.left() - m.right();
	const bool stack = count > 1 && need > room;
	const QBoxLayout::Direction dir = stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
	if (actions_->direction() != dir)
		actions_->setDirection(dir);
	// Stacked buttons keep their own width, on the left.
	const Qt::Alignment align = stack ? Qt::AlignLeft : Qt::Alignment();
	for (int i = 0; i < actions_->count(); ++i) {
		QLayoutItem *item = actions_->itemAt(i);
		if (item->widget() && item->alignment() != align)
			actions_->setAlignment(item->widget(), align);
	}
}

// ---------------------------------------------------------------------------

Disclosure::Disclosure(const QString &text, QWidget *parent) : QToolButton(parent)
{
	setObjectName(QStringLiteral("disclosure"));
	setText(text);
	setCheckable(true);
	setFocusPolicy(Qt::StrongFocus);
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setAccessibleName(text);
	connect(this, &QToolButton::toggled, this, [this] {
		setAccessibleDescription(isChecked() ? QStringLiteral("expanded") : QStringLiteral("collapsed"));
		update();
	});
}

void Disclosure::setSummary(const QString &summary)
{
	summary_ = summary;
	updateGeometry();
	update();
}

void Disclosure::setColors(const QColor &text, const QColor &summary, const QColor &focus)
{
	text_ = text;
	summaryColor_ = summary;
	focus_ = focus;
	update();
}

void Disclosure::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QToolButton::focusInEvent(e);
	update();
}

void Disclosure::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QToolButton::keyPressEvent(e);
}

void Disclosure::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QToolButton::mousePressEvent(e);
}

QSize Disclosure::sizeHint() const
{
	QFont f = font();
	f.setPixelSize(14);
	f.setWeight(QFont::DemiBold);
	const QFontMetrics fm(f);
	return QSize(24 + fm.horizontalAdvance(text() + summary_) + 16, 40);
}

void Disclosure::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QColor textColor = text_.isValid() ? text_ : palette().color(QPalette::WindowText);
	const qreal dpr = devicePixelRatioF();
	const QPixmap chevron = lineIcon(isChecked() ? QStringLiteral("chevd") : QStringLiteral("chevr"),
					 underMouse() ? textColor.lighter(115) : textColor, 16, dpr);
	const int y = (height() - 16) / 2;
	p.drawPixmap(4, y, chevron);
	QFont f = font();
	f.setPixelSize(14);
	f.setWeight(QFont::DemiBold);
	p.setFont(f);
	p.setPen(textColor);
	const QFontMetrics fm(f);
	const int x = 4 + 16 + 8;
	const QRect r(x, 0, width() - x, height());
	p.drawText(r, Qt::AlignVCenter | Qt::AlignLeft, text());
	if (!summary_.isEmpty()) {
		QFont sf = f;
		sf.setWeight(QFont::Normal);
		p.setFont(sf);
		p.setPen(summaryColor_.isValid() ? summaryColor_ : textColor);
		const int sx = x + fm.horizontalAdvance(text()) + 8;
		p.drawText(QRect(sx, 0, width() - sx, height()), Qt::AlignVCenter | Qt::AlignLeft,
			   QFontMetrics(sf).elidedText(summary_, Qt::ElideRight, width() - sx));
	}
	// A solid ring for keyboard focus only; no dotted rectangle, and nothing
	// after a click.
	if (keyFocus_.shows(this)) {
		p.setPen(QPen(focus_.isValid() ? focus_ : palette().color(QPalette::Highlight), 2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(rect()).adjusted(1, 3, -1, -3), 6, 6);
	}
}

// ---------------------------------------------------------------------------

BigMark::BigMark(QWidget *parent) : QWidget(parent)
{
	setFixedSize(52, 52);
}

void BigMark::set(const char *kind, const ThemeColors &c)
{
	const QString k = QString::fromLatin1(kind);
	color_ = k == QLatin1String("ok") ? c.ok : (k == QLatin1String("warn") ? c.warn : c.info);
	icon_ = lineIcon(k == QLatin1String("ok")
				 ? QStringLiteral("check")
				 : (k == QLatin1String("warn") ? QStringLiteral("warn") : QStringLiteral("info")),
			 color_, 28, devicePixelRatioF());
	update();
}

void BigMark::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	QColor bg = color_;
	bg.setAlphaF(0.14f);
	p.setPen(Qt::NoPen);
	p.setBrush(bg);
	p.drawEllipse(QRectF(rect()));
	p.drawPixmap(12, 12, icon_);
}

// ---------------------------------------------------------------------------

QPixmap avatarPixmap(const QImage &image, const QString &name, int px, qreal dpr)
{
	QPixmap pixmap(QSize(px, px) * dpr);
	pixmap.setDevicePixelRatio(dpr);
	pixmap.fill(Qt::transparent);
	QPainter p(&pixmap);
	p.setRenderHint(QPainter::Antialiasing);
	QPainterPath circle;
	circle.addEllipse(QRectF(0, 0, px, px));
	if (!image.isNull()) {
		p.setClipPath(circle);
		p.drawImage(QRectF(0, 0, px, px), image);
	} else {
		QLinearGradient g(0, 0, px, px);
		g.setColorAt(0, QColor(0x91, 0x46, 0xff));
		g.setColorAt(1, QColor(0x5a, 0x90, 0xbd));
		p.fillPath(circle, g);
		p.setPen(Qt::white);
		QFont f;
		f.setBold(true);
		f.setPixelSize(qMax(8, int(px * 0.48)));
		p.setFont(f);
		const QString letter = name.trimmed().isEmpty() ? QStringLiteral("?")
								: name.trimmed().left(1).toUpper();
		p.drawText(QRectF(0, 0, px, px), Qt::AlignCenter, letter);
	}
	return pixmap;
}

// ---------------------------------------------------------------------------

Field::Field(const QString &label, QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(7);
	label_ = makeLabel(label, "fieldLabel", this);
	layout->addWidget(label_);
	box_ = new QFrame(this);
	box_->setObjectName(QStringLiteral("field"));
	boxRow_ = new QHBoxLayout(box_);
	boxRow_->setContentsMargins(12, 0, 6, 0);
	boxRow_->setSpacing(8);
	edit_ = new QLineEdit(box_);
	edit_->setMinimumHeight(40);
	edit_->setAccessibleName(label);
	label_->setBuddy(edit_);
	dots_ = new QLabel(QString(22, QChar(0x2022)), box_);
	dots_->setObjectName(QStringLiteral("keyDots"));
	dots_->setAccessibleName(label);
	dots_->hide();
	boxRow_->addWidget(edit_, 1);
	boxRow_->addWidget(dots_, 1);
	layout->addWidget(box_);
	errorRow_ = new QWidget(this);
	auto *errorLayout = new QHBoxLayout(errorRow_);
	errorLayout->setContentsMargins(0, 0, 0, 0);
	errorLayout->setSpacing(6);
	errorIcon_ = new QLabel(errorRow_);
	errorIcon_->setFixedSize(15, 15);
	error_ = makeLabel(QString(), "fieldError", errorRow_, true);
	errorLayout->addWidget(errorIcon_, 0, Qt::AlignTop);
	errorLayout->addWidget(error_, 1);
	errorRow_->hide();
	layout->addWidget(errorRow_);
	hint_ = makeLabel(QString(), "fieldHint", this, true);
	hint_->hide();
	layout->addWidget(hint_);
	edit_->installEventFilter(this);
}

bool Field::eventFilter(QObject *o, QEvent *e)
{
	if (o == edit_ && (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut)) {
		box_->setProperty("focused", e->type() == QEvent::FocusIn);
		repolish(box_);
	}
	return QWidget::eventFilter(o, e);
}

void Field::setLabel(const QString &text)
{
	label_->setText(text);
	edit_->setAccessibleName(text);
	dots_->setAccessibleName(text);
}

void Field::setTrailing(QWidget *w)
{
	boxRow_->addWidget(w, 0, Qt::AlignVCenter);
}

void Field::setError(const QString &text, const ThemeColors &c)
{
	const bool invalid = !text.isEmpty();
	box_->setProperty("invalid", invalid);
	repolish(box_);
	error_->setText(text);
	errorIcon_->setPixmap(lineIcon(QStringLiteral("warn"), c.bad, 15, devicePixelRatioF()));
	errorRow_->setVisible(invalid);
	// Read with the field, as its description.
	edit_->setAccessibleDescription(text);
}

void Field::setHint(const QString &text)
{
	hint_->setText(text);
	hint_->setVisible(!text.isEmpty());
	if (edit_->accessibleDescription().isEmpty())
		edit_->setAccessibleDescription(text);
}

void Field::setMono(bool mono)
{
	edit_->setProperty("mono", mono);
	repolish(edit_);
}

void Field::setStoredMode(bool stored)
{
	stored_ = stored;
	edit_->setVisible(!stored);
	dots_->setVisible(stored);
}

// ---------------------------------------------------------------------------

ChoiceCard::ChoiceCard(const QString &title, const QString &sub, QWidget *parent)
	: QRadioButton(title, parent),
	  title_(title),
	  sub_(sub)
{
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
	setAccessibleName(title);
	setAccessibleDescription(sub);
	QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
	sp.setHeightForWidth(true);
	setSizePolicy(sp);
}

void ChoiceCard::setColors(const ThemeColors &c)
{
	colors_ = c;
	update();
}

QSize ChoiceCard::sizeHint() const
{
	return QSize(400, heightForWidth(400));
}

QSize ChoiceCard::minimumSizeHint() const
{
	return QSize(200, 60);
}

int ChoiceCard::heightForWidth(int w) const
{
	QFont tf = font();
	tf.setPixelSize(15);
	tf.setBold(true);
	QFont sf = font();
	sf.setPixelSize(13);
	const int textW = qMax(50, w - 14 - 20 - 12 - 14);
	const int th = QFontMetrics(tf).boundingRect(QRect(0, 0, textW, 1000), Qt::TextWordWrap, title_).height();
	const int sh = QFontMetrics(sf).boundingRect(QRect(0, 0, textW, 1000), Qt::TextWordWrap, sub_).height();
	return 12 + th + 2 + sh + 12;
}

void ChoiceCard::focusInEvent(QFocusEvent *e)
{
	keyFocus_.focusIn(this, e);
	QRadioButton::focusInEvent(e);
	update();
}

void ChoiceCard::keyPressEvent(QKeyEvent *e)
{
	keyFocus_.keyPressed();
	update();
	QRadioButton::keyPressEvent(e);
}

void ChoiceCard::mousePressEvent(QMouseEvent *e)
{
	keyFocus_.mousePressed();
	update();
	QRadioButton::mousePressEvent(e);
}

void ChoiceCard::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const bool on = isChecked();
	const bool ring = keyFocus_.shows(this);
	const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
	p.setPen(QPen(ring ? colors_.focus : (on ? colors_.ember : colors_.buttonBorder), on || ring ? 2 : 1));
	p.setBrush(colors_.base);
	p.drawRoundedRect(r, 10, 10);
	// indicator
	const QRectF ind(14, 14, 20, 20);
	p.setPen(QPen(on ? colors_.ember : colors_.buttonBorder, 2));
	p.setBrush(Qt::NoBrush);
	p.drawEllipse(ind.adjusted(1, 1, -1, -1));
	if (on) {
		p.setPen(Qt::NoPen);
		p.setBrush(colors_.ember);
		p.drawEllipse(ind.adjusted(5, 5, -5, -5));
	}
	QFont tf = font();
	tf.setPixelSize(15);
	tf.setBold(true);
	QFont sf = font();
	sf.setPixelSize(13);
	const int x = 14 + 20 + 12;
	const int textW = width() - x - 14;
	const int th = QFontMetrics(tf).boundingRect(QRect(0, 0, textW, 1000), Qt::TextWordWrap, title_).height();
	p.setFont(tf);
	p.setPen(colors_.text);
	p.drawText(QRect(x, 12, textW, th), Qt::TextWordWrap, title_);
	p.setFont(sf);
	p.setPen(colors_.text2);
	p.drawText(QRect(x, 12 + th + 2, textW, height() - th - 14), Qt::TextWordWrap, sub_);
}

} // namespace blufox
