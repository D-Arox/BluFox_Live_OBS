// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_parts.hpp"
#include "i18n.hpp"

#include <QEasingCurve>
#include <QHBoxLayout>
#include <QPainter>
#include <QResizeEvent>

namespace blufox {

namespace {

// Below this width the rail shows only its icons (the words would be cut).
constexpr int kWordsFrom = 112;

QIcon railIcon(const QString &name, const QColor &off, const QColor &on)
{
	QIcon icon;
	for (const qreal dpr : {1.0, 2.0}) {
		icon.addPixmap(lineIcon(name, off, 16, dpr), QIcon::Normal, QIcon::Off);
		icon.addPixmap(lineIcon(name, on, 16, dpr), QIcon::Normal, QIcon::On);
	}
	return icon;
}

} // namespace

NavRail::NavRail(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("rail"));
	setAccessibleName(T("Dock.Title"));
	auto *col = new QVBoxLayout(this);
	col->setContentsMargins(8, 10, 8, 10);
	col->setSpacing(2);
	items_ = new QVBoxLayout();
	items_->setContentsMargins(0, 0, 0, 0);
	items_->setSpacing(2);
	col->addLayout(items_);
	col->addStretch(1);
	fold_ = new QPushButton(this);
	fold_->setObjectName(QStringLiteral("railItem"));
	fold_->setProperty("quiet", true);
	fold_->setFocusPolicy(Qt::StrongFocus);
	fold_->setCursor(Qt::PointingHandCursor);
	fold_->setAutoDefault(false);
	fold_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	fold_->setIconSize(QSize(16, 16));
	keyboardFocusRing(fold_);
	connect(fold_, &QPushButton::clicked, this, &NavRail::foldClicked);
	col->addWidget(fold_);

	badge_ = makeLabel(QString(), "railBadge", this);
	badge_->setAlignment(Qt::AlignCenter);
	badge_->setAttribute(Qt::WA_TransparentForMouseEvents);
	badge_->hide();

	anim_.setDuration(160);
	anim_.setEasingCurve(QEasingCurve::OutCubic);
	connect(&anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { setWidth(v.toInt()); });
	updateWords();
}

QPushButton *NavRail::add(const QString &id, const QString &icon, const QString &text, bool page)
{
	auto *b = new QPushButton(text, this);
	b->setObjectName(QStringLiteral("railItem"));
	b->setCheckable(page);
	b->setFocusPolicy(Qt::StrongFocus);
	b->setCursor(Qt::PointingHandCursor);
	b->setAutoDefault(false);
	// The rail decides the width; the words never push it wider.
	b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	b->setIconSize(QSize(16, 16));
	describe(b, text);
	keyboardFocusRing(b);
	items_->addWidget(b);
	// Tab goes through the entries first, then to the fold button.
	setTabOrder(b, fold_);
	list_.push_back({id, icon, text, b, page});
	connect(b, &QPushButton::clicked, this, [this, id, page] {
		if (page) {
			setCurrent(id);
			emit pageChosen(id);
		} else {
			emit actionChosen(id);
		}
	});
	if (colors_.ember.isValid())
		b->setIcon(railIcon(icon, colors_.text2, colors_.emberText));
	updateWords();
	return b;
}

QPushButton *NavRail::addPage(const QString &id, const QString &icon, const QString &text)
{
	return add(id, icon, text, true);
}

QPushButton *NavRail::addAction(const QString &id, const QString &icon, const QString &text)
{
	return add(id, icon, text, false);
}

void NavRail::setCurrent(const QString &id)
{
	current_ = id;
	for (const Item &item : list_) {
		if (!item.page)
			continue;
		item.button->setChecked(item.id == id);
		item.button->setAccessibleDescription(item.id == id ? QStringLiteral("current") : QString());
	}
}

void NavRail::setItemVisible(const QString &id, bool visible)
{
	for (const Item &item : list_)
		if (item.id == id)
			item.button->setVisible(visible);
	placeBadge();
}

bool NavRail::itemVisible(const QString &id) const
{
	for (const Item &item : list_)
		if (item.id == id)
			return !item.button->isHidden();
	return false;
}

void NavRail::setOpen(bool open, bool animate)
{
	const bool changed = open != open_;
	open_ = open;
	const int target = open ? kOpen : kSlim;
	if (!animate || reducedMotion() || !isVisible()) {
		anim_.stop();
		setWidth(target);
	} else if (changed || (anim_.state() != QAbstractAnimation::Running && width_ != target)) {
		anim_.stop();
		anim_.setStartValue(width_);
		anim_.setEndValue(target);
		anim_.start();
	}
	updateWords();
}

void NavRail::setWidth(int w)
{
	if (w == width_)
		return;
	width_ = w;
	updateWords();
	emit widthChanged(w);
}

void NavRail::updateWords()
{
	// Words only where they fit; the icons stay where they are either way.
	const bool words = width_ >= kWordsFrom;
	for (const Item &item : list_) {
		const QString text = words ? item.text : QString();
		if (item.button->text() != text)
			item.button->setText(text);
		item.button->setToolTip(words ? QString() : item.text);
	}
	const QString foldText = open_ ? T("Rail.Fold") : T("Rail.Open");
	fold_->setText(words && open_ ? foldText : QString());
	describe(fold_, foldText, open_ ? T("Rail.Fold.Tip") : T("Rail.Open.Tip"));
	placeBadge();
}

void NavRail::setBadge(const QString &id, int count)
{
	badgeFor_ = count > 0 ? id : QString();
	badge_->setText(count >= 100 ? QStringLiteral("99+") : QString::number(count));
	placeBadge();
}

void NavRail::placeBadge()
{
	QPushButton *target = nullptr;
	for (const Item &item : list_)
		if (item.id == badgeFor_ && !item.button->isHidden())
			target = item.button;
	if (!target) {
		badge_->hide();
		return;
	}
	// On the icon's top right corner, in both widths.
	const QSize s = badge_->sizeHint();
	const QPoint at = target->mapTo(this, QPoint(20, 1));
	badge_->setGeometry(at.x(), at.y(), s.width(), s.height());
	badge_->show();
	badge_->raise();
}

void NavRail::applyTheme(const ThemeColors &c)
{
	colors_ = c;
	for (const Item &item : list_)
		item.button->setIcon(railIcon(item.icon, c.text2, c.emberText));
	fold_->setIcon(lineIconSet(QStringLiteral("sidebar"), c.text3));
}

// ---------------------------------------------------------------------------

CheckRow::CheckRow(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("checkRow"));
	grid_ = new QGridLayout(this);
	grid_->setContentsMargins(12, 10, 10, 10);
	grid_->setHorizontalSpacing(10);
	grid_->setVerticalSpacing(8);
	mark_ = new QLabel(this);
	mark_->setFixedSize(22, 22);
	grid_->addWidget(mark_, 0, 0, 2, 1, Qt::AlignTop);
	auto *texts = new QVBoxLayout();
	texts->setSpacing(2);
	title_ = makeLabel(QString(), "checkTitle", this, true);
	text_ = makeLabel(QString(), "checkText", this, true);
	texts->addWidget(title_);
	texts->addWidget(text_);
	grid_->addLayout(texts, 0, 1);
	grid_->setColumnStretch(1, 1);
	action_ = makeButton(QString(), "secondary", 34, this);
	action_->hide();
	connect(action_, &QPushButton::clicked, this, [this] {
		// A copy: the action usually refreshes the dock, which may set a new one.
		const std::function<void()> fn = run_;
		if (fn)
			fn();
	});
	grid_->addWidget(action_, 0, 2, Qt::AlignVCenter);
}

void CheckRow::resizeEvent(QResizeEvent *e)
{
	QFrame::resizeEvent(e);
	placeAction(e->size().width() < 250);
}

void CheckRow::placeAction(bool below)
{
	if (below == below_)
		return;
	below_ = below;
	grid_->removeWidget(action_);
	if (below)
		grid_->addWidget(action_, 1, 1, Qt::AlignLeft);
	else
		grid_->addWidget(action_, 0, 2, Qt::AlignVCenter);
}

void CheckRow::set(const char *kind, const QString &title, const QString &text, const ThemeColors &c)
{
	title_->setText(title);
	text_->setText(text);
	text_->setVisible(!text.isEmpty());
	const QString k = QString::fromLatin1(kind);
	const QColor color = k == QLatin1String("ok") ? c.ok : (k == QLatin1String("todo") ? c.warn : c.text3);
	const QString icon = k == QLatin1String("ok")
				     ? QStringLiteral("check")
				     : (k == QLatin1String("todo") ? QStringLiteral("zap") : QStringLiteral("play"));
	const qreal dpr = devicePixelRatioF();
	const QString key = icon + color.name() + QString::number(dpr);
	if (key != markKey_) {
		markKey_ = key;
		QPixmap pm(QSize(22, 22) * dpr);
		pm.setDevicePixelRatio(dpr);
		pm.fill(Qt::transparent);
		QPainter p(&pm);
		p.setRenderHint(QPainter::Antialiasing);
		QColor tint = color;
		tint.setAlphaF(0.16f);
		p.setPen(Qt::NoPen);
		p.setBrush(tint);
		p.drawEllipse(QRectF(0, 0, 22, 22));
		p.drawPixmap(QRectF(5, 5, 12, 12), lineIcon(icon, color, 12, dpr), QRectF());
		p.end();
		mark_->setPixmap(pm);
	}
	setAccessibleName(text.isEmpty() ? title : title + QStringLiteral(". ") + text);
}

void CheckRow::setAction(const QString &label, const char *buttonKind, std::function<void()> run)
{
	run_ = std::move(run);
	if (label.isEmpty()) {
		action_->hide();
		return;
	}
	action_->setText(label);
	action_->setAccessibleName(label);
	action_->setAccessibleDescription(title_->text());
	setButtonKind(action_, buttonKind);
	action_->show();
}

// ---------------------------------------------------------------------------

SceneRow::SceneRow(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("sceneRow"));
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(8, 8, 10, 8);
	row->setSpacing(10);
	thumb_ = new QLabel(this);
	thumb_->setFixedSize(96, 54);
	row->addWidget(thumb_, 0, Qt::AlignVCenter);
	auto *texts = new QVBoxLayout();
	texts->setSpacing(2);
	name_ = makeLabel(QString(), "sceneName", this, true);
	sub_ = makeLabel(QString(), "checkText", this, true);
	texts->addWidget(name_);
	texts->addWidget(sub_);
	row->addLayout(texts, 1);
	pill_ = makeLabel(QString(), "pill", this);
	pill_->setAlignment(Qt::AlignCenter);
	row->addWidget(pill_, 0, Qt::AlignVCenter);
}

void SceneRow::set(const QString &name, const QString &sub, const QString &status, const char *tone,
		   const QPixmap &thumb)
{
	name_->setText(name);
	sub_->setText(sub);
	pill_->setText(status);
	setTone(pill_, tone);
	pill_->setVisible(!status.isEmpty());
	hasThumb_ = !thumb.isNull();
	thumb_->setPixmap(thumb);
	thumb_->setVisible(hasThumb_ && width() >= 300);
	setAccessibleName(QStringList({name, sub, status}).join(QStringLiteral(". ")));
}

QSize SceneRow::minimumSizeHint() const
{
	const QSize s = QFrame::minimumSizeHint();
	return QSize(qMin(s.width(), 160), s.height());
}

void SceneRow::resizeEvent(QResizeEvent *e)
{
	QFrame::resizeEvent(e);
	// The picture only while the name still has room next to it.
	const bool show = hasThumb_ && e->size().width() >= 300;
	if (thumb_->isVisible() != show)
		thumb_->setVisible(show);
}

} // namespace blufox
