// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_windows.hpp"
#include "i18n.hpp"
#include "quick_runner.hpp"

#include "../core/status.hpp"
#include "../multistream/config.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../scenes/obs_control.hpp"

#include <obs-module.h>

#include <QApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

namespace blufox {

namespace {

QPointer<ChatWindow> g_chatWindow;
QPointer<MiniBar> g_miniBar;

ThemeColors appColors()
{
	return themeColors(QApplication::palette());
}

} // namespace

// --- ChatWindow ---------------------------------------------------------------

ChatWindow::ChatWindow(QWidget *parent) : QWidget(parent, Qt::Window)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setAttribute(Qt::WA_DeleteOnClose, true);
	setWindowTitle(T("ChatWindow.Title"));
	setWindowIcon(logoIcon());
	resize(380, 520);
	auto *col = new QVBoxLayout(this);
	col->setContentsMargins(0, 0, 0, 0);
	col->setSpacing(0);

	auto *bar = new QFrame(this);
	bar->setObjectName(QStringLiteral("dockTabs"));
	auto *row = new QHBoxLayout(bar);
	row->setContentsMargins(10, 6, 8, 6);
	row->setSpacing(6);
	filters_ = new FilterPills(bar);
	filters_->addPill(QStringLiteral("all"), T("Chat.Filter.All"));
	filters_->addPill(QStringLiteral("twitch"), QStringLiteral("Twitch"));
	filters_->addPill(QStringLiteral("youtube"), QStringLiteral("YouTube"));
	row->addWidget(filters_, 1);
	pin_ = makeIconButton(QStringLiteral("pin"), T("Window.KeepOnTop"), bar);
	pin_->setCheckable(true);
	row->addWidget(pin_);
	col->addWidget(bar);

	panel_ = new ChatPanel(ChatPanel::Mode::Column, this);
	col->addWidget(panel_, 1);

	connect(filters_, &FilterPills::chosen, this, [this](const QString &id) {
		panel_->setFilter(id == QLatin1String("twitch")
					  ? ChatPanel::Filter::Twitch
					  : (id == QLatin1String("youtube") ? ChatPanel::Filter::YouTube
									    : ChatPanel::Filter::All));
	});
	connect(pin_, &QToolButton::toggled, this, &ChatWindow::setOnTop);
	connect(&BluFoxApi::instance(), &BluFoxApi::chatUpdated, panel_, &ChatPanel::refresh);
	applyTheme();
}

ChatWindow *ChatWindow::current()
{
	return g_chatWindow;
}

void ChatWindow::showWindow(QWidget *near)
{
	if (!g_chatWindow) {
		g_chatWindow = new ChatWindow(near ? near->window() : nullptr);
		if (near) {
			const QRect g = near->window()->geometry();
			g_chatWindow->move(g.center() - QPoint(190, 260));
		}
	}
	g_chatWindow->show();
	g_chatWindow->raise();
	g_chatWindow->activateWindow();
}

void ChatWindow::setOnTop(bool on)
{
	onTop_ = on;
	const bool visible = isVisible();
	setWindowFlag(Qt::WindowStaysOnTopHint, on);
	if (visible)
		show();
	pin_->setAccessibleDescription(on ? T("Window.OnTop") : QString());
	applyTheme();
}

void ChatWindow::applyTheme()
{
	colors_ = appColors();
	setStyleSheet(dockStyleSheet(colors_));
	setIconButtonIcon(pin_, QStringLiteral("pin"), onTop_ ? colors_.emberText : colors_.text2);
	panel_->applyTheme(colors_);
}

void ChatWindow::changeEvent(QEvent *e)
{
	if (e->type() == QEvent::PaletteChange)
		QTimer::singleShot(0, this, &ChatWindow::applyTheme);
	QWidget::changeEvent(e);
}

void ChatWindow::showEvent(QShowEvent *e)
{
	QWidget::showEvent(e);
	// The chat is asked for while this window is open (dock only, read-only).
	BluFoxApi::instance().setChatActive(BluFoxApi::instance().isSignedIn());
	panel_->refresh();
}

void ChatWindow::hideEvent(QHideEvent *e)
{
	QWidget::hideEvent(e);
}

// --- MiniBar ------------------------------------------------------------------

MiniBar::MiniBar(QWidget *parent) : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAttribute(Qt::WA_TranslucentBackground, true);
	setAttribute(Qt::WA_DeleteOnClose, true);
	setWindowTitle(T("MiniBar.Title"));
	setAccessibleName(T("MiniBar.Title"));
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(14, 10, 10, 10);
	row->setSpacing(10);
	fox_ = new QLabel(this);
	fox_->setFixedSize(18, 18);
	row->addWidget(fox_);
	auto *live = new QWidget(this);
	auto *lr = new QHBoxLayout(live);
	lr->setContentsMargins(0, 0, 0, 0);
	lr->setSpacing(6);
	dot_ = new Dot(7, live);
	time_ = makeLabel(QString(), "miniTime", live);
	lr->addWidget(dot_);
	lr->addWidget(time_);
	row->addWidget(live);
	viewers_ = makeLabel(QString(), "miniViewers", this);
	row->addWidget(viewers_);
	auto *sep1 = new QFrame(this);
	sep1->setObjectName(QStringLiteral("vline"));
	sep1->setFixedSize(1, 24);
	row->addWidget(sep1);
	scenesRow_ = new QHBoxLayout();
	scenesRow_->setSpacing(6);
	row->addLayout(scenesRow_);
	auto *sep2 = new QFrame(this);
	sep2->setObjectName(QStringLiteral("vline"));
	sep2->setFixedSize(1, 24);
	row->addWidget(sep2);
	for (const QuickAction a : {QuickAction::Marker, QuickAction::Clip, QuickAction::PauseAlerts}) {
		const QuickActionInfo &info = quickActionInfo(a);
		QToolButton *b = makeIconButton(QString::fromLatin1(info.icon), T(info.labelKey), this);
		b->setProperty("action", int(a));
		connect(b, &QToolButton::clicked, this, [a] { QuickRunner::instance().run(a); });
		actionButtons_.push_back(b);
		row->addWidget(b);
	}
	pin_ = makeIconButton(QStringLiteral("pin"), T("Window.KeepOnTop"), this);
	pin_->setCheckable(true);
	pin_->setChecked(Config::instance().miniBarOnTop);
	connect(pin_, &QToolButton::toggled, this, [this](bool on) {
		Config::instance().miniBarOnTop = on;
		Config::instance().save();
		setOnTop(on);
	});
	row->addWidget(pin_);
	close_ = makeIconButton(QStringLiteral("x"), T("Common.Close"), this);
	connect(close_, &QToolButton::clicked, this, &QWidget::close);
	row->addWidget(close_);

	clock_.setInterval(1000);
	connect(&clock_, &QTimer::timeout, this, &MiniBar::refresh);
	clock_.start();
	connect(&OutputManager::instance(), &OutputManager::changed, this, &MiniBar::refresh);
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, &MiniBar::refresh);
	connect(&QuickRunner::instance(), &QuickRunner::changed, this, &MiniBar::refresh);
	setWindowFlag(Qt::WindowStaysOnTopHint, Config::instance().miniBarOnTop);
	applyTheme();
	refresh();
}

bool MiniBar::isOpen()
{
	return g_miniBar && g_miniBar->isVisible();
}

void MiniBar::toggle(QWidget *near)
{
	if (g_miniBar) {
		g_miniBar->close();
		return;
	}
	g_miniBar = new MiniBar(near ? near->window() : nullptr);
	g_miniBar->adjustSize();
	// Top centre of the screen OBS is on, out of the game's way.
	QScreen *screen = near ? near->screen() : QGuiApplication::primaryScreen();
	if (screen) {
		const QRect a = screen->availableGeometry();
		g_miniBar->move(a.center().x() - g_miniBar->width() / 2, a.top() + 24);
	}
	g_miniBar->show();
}

void MiniBar::setOnTop(bool on)
{
	const QPoint at = pos();
	setWindowFlag(Qt::WindowStaysOnTopHint, on);
	move(at);
	show();
	applyTheme();
}

void MiniBar::rebuildScenes()
{
	const QStringList names = obsctl::sceneNames().mid(0, 6);
	if (names == sceneNames_)
		return;
	sceneNames_ = names;
	for (QPushButton *b : sceneButtons_)
		b->deleteLater();
	sceneButtons_.clear();
	int k = 1;
	for (const QString &n : names) {
		auto *b = new QPushButton(QStringLiteral("%1  %2").arg(k).arg(n), this);
		b->setObjectName(QStringLiteral("miniScene"));
		b->setCursor(Qt::PointingHandCursor);
		b->setFocusPolicy(Qt::StrongFocus);
		b->setAutoDefault(false);
		keyboardFocusRing(b);
		describe(b, n, T("Scenes.TileTip").arg(n).arg(k));
		connect(b, &QPushButton::clicked, this, [n] { obsctl::setProgramScene(n); });
		scenesRow_->addWidget(b);
		sceneButtons_.push_back(b);
		++k;
	}
	adjustSize();
}

void MiniBar::refresh()
{
	rebuildScenes();
	const QString program = obsctl::programScene();
	for (QPushButton *b : sceneButtons_) {
		const bool current = b->accessibleName() == program;
		if (b->property("current").toBool() != current) {
			b->setProperty("current", current);
			repolish(b);
		}
	}
	const bool live = OutputManager::instance().anyActive();
	const qint64 since = OutputManager::instance().liveSinceMs();
	time_->setText(live ? QString::fromStdString(
				      formatClock(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0))
			    : T("Dock.Offline"));
	time_->setProperty("live", live);
	repolish(time_);
	dot_->setColor(live ? QColor(0xff, 0x3b, 0x4a) : colors_.idle);
	const ChannelSummary &s = BluFoxApi::instance().summary();
	const bool viewers = live && s.valid && s.viewers >= 0;
	viewers_->setVisible(viewers);
	if (viewers)
		viewers_->setText(QLocale(QString::fromUtf8(obs_get_locale())).toString(s.viewers));
	for (QToolButton *b : actionButtons_) {
		const auto a = QuickAction(b->property("action").toInt());
		b->setVisible(QuickRunner::instance().canRun(a));
		const bool on = QuickRunner::instance().isActive(a);
		setIconButtonIcon(b, QString::fromLatin1(quickActionInfo(a).icon),
				  on ? colors_.emberText : colors_.text2);
	}
}

void MiniBar::applyTheme()
{
	colors_ = appColors();
	setStyleSheet(dockStyleSheet(colors_));
	fox_->setPixmap(foxMark(18, devicePixelRatioF()));
	setIconButtonIcon(pin_, QStringLiteral("pin"), pin_->isChecked() ? colors_.emberText : colors_.text2);
	setIconButtonIcon(close_, QStringLiteral("x"), colors_.text2);
	refresh();
}

void MiniBar::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(QPen(colors_.buttonBorder, 1));
	p.setBrush(colors_.background);
	p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
}

void MiniBar::changeEvent(QEvent *e)
{
	if (e->type() == QEvent::PaletteChange)
		QTimer::singleShot(0, this, &MiniBar::applyTheme);
	QWidget::changeEvent(e);
}

void MiniBar::mousePressEvent(QMouseEvent *e)
{
	if (e->button() == Qt::LeftButton) {
		dragging_ = true;
		dragFrom_ = e->globalPosition().toPoint() - frameGeometry().topLeft();
	}
	QWidget::mousePressEvent(e);
}

void MiniBar::mouseMoveEvent(QMouseEvent *e)
{
	if (dragging_)
		move(e->globalPosition().toPoint() - dragFrom_);
	QWidget::mouseMoveEvent(e);
}

void MiniBar::mouseReleaseEvent(QMouseEvent *e)
{
	dragging_ = false;
	QWidget::mouseReleaseEvent(e);
}

} // namespace blufox
