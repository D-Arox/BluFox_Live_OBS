// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_parts.hpp"
#include "i18n.hpp"

#include <QHBoxLayout>
#include <QPainter>
#include <QResizeEvent>

namespace blufox {

CheckRow::CheckRow(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("checkRow"));
	grid_ = new QGridLayout(this);
	grid_->setContentsMargins(12, 7, 10, 7);
	grid_->setHorizontalSpacing(10);
	grid_->setVerticalSpacing(6);
	mark_ = new QLabel(this);
	mark_->setFixedSize(22, 22);
	grid_->addWidget(mark_, 0, 0, 1, 1, Qt::AlignVCenter);
	auto *texts = new QVBoxLayout();
	texts->setSpacing(1);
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
