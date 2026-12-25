// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_windows.hpp"
#include "i18n.hpp"
#include "quick_runner.hpp"

#include "../core/brand.hpp"
#include "../core/status.hpp"
#include "../multistream/config.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/live_service.hpp"
#include "../scenes/obs_control.hpp"

#include <obs-module.h>

#include <QApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

namespace blufox {

namespace {

QPointer<ChatWindow> g_chatWindow;
QPointer<MiniBar> g_miniBar;

// The chat window and the mini bar are part of the dock: the BluFox Live look.
ThemeColors appColors()
{
	return brandColors();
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
	resize(380, 560);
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

	// Twitch's chat modes, as Twitch has them now.
	modes_ = new QFrame(this);
	modes_->setObjectName(QStringLiteral("chatModes"));
	auto *mr = new QHBoxLayout(modes_);
	mr->setContentsMargins(14, 6, 12, 6);
	mr->setSpacing(8);
	followers_ = new Switch(modes_);
	followers_->setAccessibleName(T("ChatModes.Followers"));
	emote_ = new Switch(modes_);
	emote_->setAccessibleName(T("ChatModes.Emote"));
	mr->addWidget(makeLabel(T("ChatModes.Followers"), "settingsLabel", modes_));
	mr->addWidget(followers_);
	mr->addStretch(1);
	mr->addWidget(makeLabel(T("ChatModes.Emote"), "settingsLabel", modes_));
	mr->addWidget(emote_);
	modes_->hide();
	col->addWidget(modes_);
	connect(followers_, &Switch::clicked, this, [this](bool on) {
		followers_->setEnabled(false);
		LiveService::instance().setFollowersOnly(on);
	});
	connect(emote_, &Switch::clicked, this, [this](bool on) {
		emote_->setEnabled(false);
		LiveService::instance().setEmoteOnly(on);
	});

	panel_ = new ChatPanel(ChatPanel::Mode::Column, this);
	col->addWidget(panel_, 1);

	status_ = makeLabel(QString(), "chatStatus", this, true);
	status_->setContentsMargins(14, 4, 14, 0);
	status_->hide();
	col->addWidget(status_);
	statusTimer_.setSingleShot(true);
	connect(&statusTimer_, &QTimer::timeout, status_, &QWidget::hide);

	// Send as yourself, in Twitch chat.
	composer_ = new QFrame(this);
	composer_->setObjectName(QStringLiteral("composer"));
	auto *cr = new QHBoxLayout(composer_);
	cr->setContentsMargins(10, 8, 10, 10);
	cr->setSpacing(8);
	input_ = new QLineEdit(composer_);
	input_->setObjectName(QStringLiteral("dockField"));
	input_->setMaxLength(kChatSendMax);
	input_->setAccessibleName(T("ChatWindow.SendName"));
	cr->addWidget(input_, 1);
	send_ = makeIconButton(QStringLiteral("send"), T("ChatWindow.Send"), composer_, 38);
	send_->setObjectName(QStringLiteral("sendButton"));
	cr->addWidget(send_);
	col->addWidget(composer_);
	connect(input_, &QLineEdit::returnPressed, this, &ChatWindow::send);
	connect(send_, &QToolButton::clicked, this, &ChatWindow::send);
	connect(input_, &QLineEdit::textChanged, this, [this] { refreshTools(); });

	connect(filters_, &FilterPills::chosen, this, [this](const QString &id) {
		panel_->setFilter(id == QLatin1String("twitch")
					  ? ChatPanel::Filter::Twitch
					  : (id == QLatin1String("youtube") ? ChatPanel::Filter::YouTube
									    : ChatPanel::Filter::All));
		refreshTools();
	});
	connect(pin_, &QToolButton::toggled, this, &ChatWindow::setOnTop);
	connect(&BluFoxApi::instance(), &BluFoxApi::chatUpdated, panel_, &ChatPanel::refresh);
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, &ChatWindow::refreshTools);
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, &ChatWindow::refreshTools);
	connect(panel_, &ChatPanel::moderateRequested, this, &ChatWindow::moderate);

	LiveService &live = LiveService::instance();
	connect(&live, &LiveService::chatModesChanged, this, &ChatWindow::refreshTools);
	connect(&live, &LiveService::actionFinished, this, [this](const QString &action, bool ok, const QString &key) {
		if (action == QLatin1String("chatmodes")) {
			followers_->setEnabled(true);
			emote_->setEnabled(true);
			refreshTools(); // back to what Twitch has when it failed
			say(TK(key), !ok);
		} else if (action == QLatin1String("moderate")) {
			say(TK(key), !ok);
		}
	});
	// A deleted line leaves the chat once the bot has done it; when it
	// doesn't, the bot most likely isn't a moderator in the channel.
	connect(&live, &LiveService::deleteQueued, this,
		[this](const QString &id) { deleting_.insert(id, QDateTime::currentMSecsSinceEpoch()); });
	deleteCheck_.setInterval(3000);
	connect(&deleteCheck_, &QTimer::timeout, this, [this] {
		if (deleting_.isEmpty())
			return;
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const auto &lines = BluFoxApi::instance().chat().lines();
		for (auto it = deleting_.begin(); it != deleting_.end();) {
			bool still = false;
			for (const ChatLine &l : lines)
				if (l.platform == ChatPlatform::Twitch && QString::fromStdString(l.id) == it.key())
					still = !l.deleted;
			if (!still) {
				it = deleting_.erase(it);
			} else if (now - it.value() > 15000) {
				say(T("ChatWindow.NotModerator"), true);
				it = deleting_.erase(it);
			} else {
				++it;
			}
		}
	});
	deleteCheck_.start();
	applyTheme();
}

void ChatWindow::say(const QString &text, bool problem)
{
	if (text.isEmpty())
		return;
	status_->setText(text);
	status_->setProperty("problem", problem);
	repolish(status_);
	status_->setAccessibleDescription(text);
	status_->show();
	statusTimer_.start(problem ? 9000 : 5000);
}

void ChatWindow::refreshTools()
{
	LiveService &live = LiveService::instance();
	const BluFoxApi &api = BluFoxApi::instance();
	const bool signedIn = api.isSignedIn();
	// Chat modes: only once Twitch said how they are (never a guess).
	const ChatModes &m = live.chatModes();
	modes_->setVisible(signedIn && live.supports(LiveFeature::ChatModes) && m.valid);
	if (m.valid) {
		if (followers_->isEnabled())
			followers_->setChecked(m.followersOnly);
		if (emote_->isEnabled())
			emote_->setChecked(m.emoteOnly);
	}
	panel_->setModeration(signedIn && live.supports(LiveFeature::ChatModerate));
	// Sending: as the person's own Twitch account. YouTube can't be written
	// to from BluFox, so the YouTube view says so instead.
	const bool canSend = signedIn && live.supports(LiveFeature::ChatSend);
	composer_->setVisible(canSend);
	const bool youtube = filters_->current() == QLatin1String("youtube");
	input_->setEnabled(!youtube && !sending_);
	input_->setPlaceholderText(youtube ? T("ChatWindow.NoYouTube") : T("ChatWindow.SendAsYou"));
	send_->setEnabled(!youtube && !sending_ && !cleanChatText(input_->text()).isEmpty());
}

void ChatWindow::send()
{
	const QString text = cleanChatText(input_->text());
	if (text.isEmpty() || sending_)
		return;
	sending_ = true;
	refreshTools();
	LiveService::instance().sendChat(text, this, [this](bool ok, const QString &key) {
		sending_ = false;
		if (ok)
			input_->clear();
		else
			say(TK(key), true);
		refreshTools();
		input_->setFocus();
	});
}

void ChatWindow::moderate(const QString &messageId, int action, const QString &name)
{
	ModAction a = ModAction::Delete;
	if (action == 1)
		a = ModAction::Timeout;
	if (action == 2) {
		// A ban stays until someone lifts it: ask first.
		QMessageBox box(QMessageBox::Question, T("ChatWindow.BanTitle").arg(name),
				T("ChatWindow.BanText").arg(name), QMessageBox::NoButton, this);
		QPushButton *ban = box.addButton(T("ChatWindow.BanConfirm"), QMessageBox::DestructiveRole);
		box.addButton(T("Common.Cancel"), QMessageBox::RejectRole);
		box.exec();
		if (box.clickedButton() != ban)
			return;
		a = ModAction::Ban;
	}
	LiveService::instance().moderate(messageId, a);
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
	setIconButtonIcon(pin_, QStringLiteral("pin"), onTop_ ? colors_.emberText : colors_.text2);
}

void ChatWindow::applyTheme()
{
	// Our own style sheet sends a palette change too: only a new theme counts.
	const ThemeColors c = appColors();
	if (colors_.ember.isValid() && c.background == colors_.background && c.text == colors_.text)
		return;
	colors_ = c;
	setStyleSheet(dockStyleSheet(colors_));
	setIconButtonIcon(pin_, QStringLiteral("pin"), onTop_ ? colors_.emberText : colors_.text2);
	setIconButtonIcon(send_, QStringLiteral("send"), colors_.onEmber, 16);
	styleSwitch(followers_, colors_);
	styleSwitch(emote_, colors_);
	panel_->applyTheme(colors_);
	refreshTools();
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
	// The chat is asked for while this window is open (dock only).
	BluFoxApi::instance().setChatActive(BluFoxApi::instance().isSignedIn());
	LiveService::instance().refreshChatModes();
	refreshTools();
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
	auto *count = new QWidget(this);
	auto *cr = new QHBoxLayout(count);
	cr->setContentsMargins(0, 0, 0, 0);
	cr->setSpacing(5);
	viewersIcon_ = new QLabel(count);
	viewersIcon_->setFixedSize(13, 13);
	viewers_ = makeLabel(QString(), "miniViewers", count);
	cr->addWidget(viewersIcon_);
	cr->addWidget(viewers_);
	row->addWidget(count);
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
	setIconButtonIcon(pin_, QStringLiteral("pin"), on ? colors_.emberText : colors_.text2);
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
	dot_->setColor(live ? colors_.liveRed : colors_.idle);
	const ChannelSummary &s = BluFoxApi::instance().summary();
	const bool viewers = live && s.valid && s.viewers >= 0;
	viewers_->setVisible(viewers);
	viewersIcon_->setVisible(viewers);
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
	// Our own style sheet sends a palette change too: only a new theme counts.
	const ThemeColors c = appColors();
	if (colors_.ember.isValid() && c.background == colors_.background && c.text == colors_.text)
		return;
	colors_ = c;
	setStyleSheet(dockStyleSheet(colors_));
	fox_->setPixmap(foxMark(18, devicePixelRatioF()));
	viewersIcon_->setPixmap(lineIcon(QStringLiteral("eye"), colors_.text3, 13, devicePixelRatioF()));
	setIconButtonIcon(pin_, QStringLiteral("pin"), pin_->isChecked() ? colors_.emberText : colors_.text2);
	setIconButtonIcon(close_, QStringLiteral("x"), colors_.text2);
	refresh();
}

void MiniBar::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(QPen(QColor(brand::kFrame.r, brand::kFrame.g, brand::kFrame.b), 1));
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
