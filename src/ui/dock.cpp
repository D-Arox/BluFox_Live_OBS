// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's shell: header, tabs, the slim strip, the "…" menu, the size
// modes and the refresh that drives every tab.
#include "dock.hpp"
#include "dock_internal.hpp"
#include "dock_windows.hpp"
#include "i18n.hpp"
#include "quick_runner.hpp"
#include "scene_builder.hpp"
#include "settings_dialog.hpp"
#include "widgets.hpp"
#include "wizard.hpp"

#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/live_service.hpp"
#include "../net/update_check.hpp"
#include "../net/updater.hpp"
#include "../scenes/obs_control.hpp"
#include "../scenes/scene_snapshots.hpp"
#include "../scenes/scene_sync.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>

#include <QApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QResizeEvent>

namespace blufox {

using namespace dock;

namespace {

// Below this width the dock is a strip of icons; from the wide width on, the
// live screen gets a second column with activity, health and chat.
constexpr int kSlimBelow = 200;
constexpr int kWideFrom = 600;
constexpr const char *kHelpUrl = "https://github.com/D-Arox/BluFox_Live_OBS#readme";

QDockWidget *dockOf(QWidget *w)
{
	for (QWidget *p = w; p; p = p->parentWidget())
		if (auto *d = qobject_cast<QDockWidget *>(p))
			return d;
	return nullptr;
}

// A QStackedWidget that only asks for the room its current page needs, so a
// slim dock is not held wide by the hidden standard page.
class CurrentStack : public QStackedWidget {
public:
	using QStackedWidget::QStackedWidget;
	QSize sizeHint() const override
	{
		return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint();
	}
	QSize minimumSizeHint() const override
	{
		return currentWidget() ? currentWidget()->minimumSizeHint() : QStackedWidget::minimumSizeHint();
	}
};

// The dock's root: never holds OBS's dock wider than the slim strip, so it can
// be dragged down to an icon strip; the standard page is laid out again
// (or swapped for the strip) as it gets narrower.
class RootStack : public CurrentStack {
public:
	using CurrentStack::CurrentStack;
	QSize minimumSizeHint() const override { return QSize(68, CurrentStack::minimumSizeHint().height()); }
};

} // namespace

BluFoxDock::BluFoxDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAccessibleName(T("Dock.Title"));
	setAttribute(Qt::WA_StyledBackground, true);
	setFocusPolicy(Qt::ClickFocus);
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	root_ = new RootStack(this);
	// The stacks answer for their size themselves (see CurrentStack): their
	// layouts must not pin them to the largest page's minimum.
	root_->layout()->setSizeConstraint(QLayout::SetNoConstraint);
	outer->setSizeConstraint(QLayout::SetNoConstraint);
	outer->addWidget(root_);

	standard_ = new QWidget(root_);
	auto *col = new QVBoxLayout(standard_);
	col->setContentsMargins(0, 0, 0, 0);
	col->setSpacing(0);
	col->addWidget(buildHeader());
	tabs_ = new DockTabs(standard_);
	tabs_->addTab(QStringLiteral("live"), T("Tab.Live"));
	tabs_->addTab(QStringLiteral("scenes"), T("Tab.Scenes"));
	tabs_->addTab(QStringLiteral("chat"), T("Tab.Chat"));
	tabs_->addTab(QStringLiteral("activity"), T("Tab.Activity"));
	tabs_->setCurrent(QStringLiteral("live"));
	col->addWidget(tabs_);
	pages_ = new CurrentStack(standard_);
	pages_->layout()->setSizeConstraint(QLayout::SetNoConstraint);
	livePage_ = buildLivePage();
	scenesPage_ = buildScenesPage();
	chat_ = new ChatPanel(ChatPanel::Mode::Tab, pages_);
	activityPage_ = buildActivityPage();
	pages_->addWidget(livePage_);
	pages_->addWidget(scenesPage_);
	pages_->addWidget(chat_);
	pages_->addWidget(activityPage_);
	col->addWidget(pages_, 1);
	root_->addWidget(standard_);
	slim_ = buildSlim();
	root_->addWidget(slim_);
	root_->setCurrentWidget(standard_);

	connect(tabs_, &DockTabs::chosen, this, [this](const QString &id) {
		showTab(id == QLatin1String("scenes")
				? Tab::Scenes
				: (id == QLatin1String("chat")
					   ? Tab::Chat
					   : (id == QLatin1String("activity") ? Tab::Activity : Tab::Live)));
	});
	connect(chat_, &ChatPanel::connectRequested, this, &BluFoxDock::signIn);
	connect(chat_, &ChatPanel::unreadChanged, this,
		[this](int n) { tabs_->setBadge(QStringLiteral("chat"), tab_ == Tab::Chat ? 0 : n); });

	OutputManager &om = OutputManager::instance();
	connect(&om, &OutputManager::changed, this, &BluFoxDock::refresh);
	connect(&om, &OutputManager::liveChanged, this, [this] {
		updateChatPolling();
		updateQueuePolling();
	});

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::summaryUpdated, this, [this] {
		const ChannelSummary &s = BluFoxApi::instance().summary();
		if (live_ && s.valid && s.viewers >= 0) {
			recap_.viewers(s.viewers);
			if (startViewers_ < 0)
				startViewers_ = s.viewers;
			const qint64 now = QDateTime::currentMSecsSinceEpoch();
			viewerHistory_.push_back({now, s.viewers});
			while (!viewerHistory_.empty() && now - viewerHistory_.front().first > 10 * 60 * 1000)
				viewerHistory_.erase(viewerHistory_.begin());
		}
		refresh();
	});
	connect(&SceneSync::instance(), &SceneSync::changed, this, [this] {
		scenesDirty_ = true;
		refresh();
	});
	connect(&api, &BluFoxApi::avatarUpdated, this, &BluFoxDock::refresh);
	connect(&api, &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		if (signedIn)
			tokenRejected_ = false;
		refresh();
		updateChatPolling();
		updateQueuePolling();
	});
	connect(&api, &BluFoxApi::tokenRejected, this, [this] {
		tokenRejected_ = true;
		refresh();
	});
	connect(&api, &BluFoxApi::actionFinished, this, [this](const QString &action, bool ok, const QString &textKey) {
		flash(T(textKey));
		// A clip made while live is a moment to keep.
		if (ok && action == QLatin1String("clip") && live_)
			recap_.clip(QDateTime::currentMSecsSinceEpoch(), T("Recap.Clip").toStdString());
	});
	connect(&api, &BluFoxApi::markerAdded, this, [this](int positionSeconds) {
		if (positionSeconds >= 0)
			recap_.marker(positionSeconds, T("Recap.Marker").toStdString());
	});

	LiveService &liveService = LiveService::instance();
	connect(&liveService, &LiveService::queueChanged, this, [this] {
		const QueueView &q = LiveService::instance().queue();
		if (q.now)
			recap_.event(*q.now);
		for (const QueueEntry &e : q.played)
			recap_.event(e);
		refreshActivity();
		refreshMoment();
		refreshEvent();
		refreshActions();
		refreshWide();
	});
	connect(&liveService, &LiveService::actionFinished, this,
		[this](const QString &, bool, const QString &textKey) { flash(TK(textKey)); });
	connect(&liveService, &LiveService::boxArtLoaded, this, [this](const QString &templ) {
		refreshInfoLine();
		refreshMoment();
		// The category search's results and the chosen category.
		LiveService &live = LiveService::instance();
		for (QLabel *art : infoResults_->findChildren<QLabel *>()) {
			if (art->property("boxArt").toString() == templ)
				art->setPixmap(boxArtPixmap(live.boxArt(templ), art->property("name").toString(), 36,
							    devicePixelRatioF(), colors_));
		}
		if (infoCategoryArtUrl_ == templ)
			infoCategoryArt_->setPixmap(boxArtPixmap(live.boxArt(templ), infoCategoryName_->text(), 36,
								 devicePixelRatioF(), colors_));
	});
	connect(&liveService, &LiveService::boxArtFound, this, [this] { refreshMoment(); });
	connect(&liveService, &LiveService::chatModesChanged, this, [this] { refreshMoment(); });
	connect(&liveService, &LiveService::goalsChanged, this, [this] {
		if (openSheet_ == Sheet::Actions)
			refreshActionSettings();
	});
	connect(&liveService, &LiveService::recapChanged, this, [this] {
		if (phase_ == Phase::After)
			refreshAfter();
	});
	connect(&liveService, &LiveService::actionFinished, this, [this](const QString &action, bool ok) {
		if (action == QLatin1String("highlights")) {
			highlightsPosting_ = false;
			highlightsPosted_ = highlightsPosted_ || ok;
			refresh();
		}
	});

	QuickRunner &runner = QuickRunner::instance();
	connect(&runner, &QuickRunner::changed, this, [this] {
		refreshActions();
		refreshSlim();
	});
	connect(&runner, &QuickRunner::feedback, this, &BluFoxDock::flash);
	connect(&runner, &QuickRunner::choiceNeeded, this, &BluFoxDock::showActionChoices);
	connect(&runner, &QuickRunner::settingsNeeded, this, [this](QuickAction a) {
		openActionsEditor();
		const auto &chosen = editLayout_.chosen;
		const auto it = std::find(chosen.begin(), chosen.end(), a);
		if (it != chosen.end()) {
			editSelected_ = int(it - chosen.begin());
			refreshActionsEditor();
		}
		flash(T("Actions.SetUpFirst").arg(T(quickActionInfo(a).labelKey)));
	});
	connect(&runner, &QuickRunner::raidTargetNeeded, this, &BluFoxDock::askRaidTarget);

	connect(&UpdateCheck::instance(), &UpdateCheck::updateAvailable, this, [this] { refresh(); });
	connect(&Updater::instance(), &Updater::changed, this, &BluFoxDock::refresh);

	clock_.setInterval(1000);
	connect(&clock_, &QTimer::timeout, this, [this] {
		refreshHeader();
		refreshSlim();
		if (openSheet_ == Sheet::Recording)
			refreshRecordingSheet();
		refreshEvent();
	});
	clock_.start();

	// Pictures of the scenes, while they are on screen.
	snapshotTimer_.setInterval(2000);
	connect(&snapshotTimer_, &QTimer::timeout, this, &BluFoxDock::takeSnapshots);
	connect(&SceneSnapshots::instance(), &SceneSnapshots::ready, this, &BluFoxDock::snapshotReady);

	// What each output really sends, and the CPU, once a second.
	statsTimer_.setInterval(1000);
	connect(&statsTimer_, &QTimer::timeout, this, [this] {
		if (!OutputManager::instance().frontendReady())
			return;
		cpu_ = obsctl::cpuPercent();
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		std::map<QString, uint64_t> totals = OutputManager::instance().sentBytes();
		for (auto it = meters_.begin(); it != meters_.end();) {
			if (!totals.count(it->first))
				it = meters_.erase(it);
			else
				++it;
		}
		sentKbps_.clear();
		for (const auto &t : totals) {
			BitrateMeter &m = meters_[t.first];
			m.add(t.second, now);
			sentKbps_[t.first] = m.kbps();
		}
	});
	statsTimer_.start();

	applyTheme();
	refresh();
	updateChatPolling();
}

QWidget *BluFoxDock::buildHeader()
{
	// The fox, LIVE with the time (or Offline), viewers, pop out and "…".
	header_ = new QFrame(this);
	header_->setObjectName(QStringLiteral("dockHeader"));
	auto *row = new QHBoxLayout(header_);
	row->setContentsMargins(14, 0, 10, 0);
	row->setSpacing(10);
	header_->setFixedHeight(48);
	headerFox_ = new QLabel(header_);
	headerFox_->setFixedSize(20, 20);
	headerFox_->setAccessibleName(T("Dock.Title"));
	row->addWidget(headerFox_, 0, Qt::AlignVCenter);
	statusPill_ = makeLabel(QString(), "statusPill", header_);
	statusPill_->setTextFormat(Qt::RichText);
	statusPill_->setAlignment(Qt::AlignCenter);
	row->addWidget(statusPill_, 0, Qt::AlignVCenter);
	viewersHost_ = new QWidget(header_);
	auto *vr = new QHBoxLayout(viewersHost_);
	vr->setContentsMargins(0, 0, 0, 0);
	vr->setSpacing(5);
	viewersIcon_ = new QLabel(viewersHost_);
	viewersIcon_->setFixedSize(14, 14);
	viewers_ = makeLabel(QString(), "headerViewers", viewersHost_);
	viewers_->setTextFormat(Qt::RichText);
	vr->addWidget(viewersIcon_);
	vr->addWidget(viewers_);
	row->addWidget(viewersHost_, 0, Qt::AlignVCenter);
	row->addStretch(1);
	popOut_ = makeIconButton(QStringLiteral("external"), T("Dock.PopOut"), header_);
	connect(popOut_, &QToolButton::clicked, this, &BluFoxDock::popOut);
	row->addWidget(popOut_, 0, Qt::AlignVCenter);
	more_ = new QToolButton(header_);
	more_->setObjectName(QStringLiteral("more"));
	more_->setPopupMode(QToolButton::InstantPopup);
	more_->setFocusPolicy(Qt::StrongFocus);
	keyboardFocusRing(more_);
	more_->setCursor(Qt::PointingHandCursor);
	more_->setIconSize(QSize(18, 18));
	describe(more_, T("Dock.More"), T("Dock.More.Tip"));
	menu_ = new QMenu(more_);
	more_->setMenu(menu_);
	connect(menu_, &QMenu::aboutToShow, this, &BluFoxDock::buildMenu);
	row->addWidget(more_, 0, Qt::AlignVCenter);
	return header_;
}

QWidget *BluFoxDock::buildSlim()
{
	auto *w = new QWidget(this);
	w->setObjectName(QStringLiteral("slimStrip"));
	w->setAccessibleName(T("Dock.Slim"));
	auto *col = new QVBoxLayout(w);
	col->setContentsMargins(0, 12, 0, 12);
	col->setSpacing(8);
	col->setAlignment(Qt::AlignHCenter);
	slimFox_ = new QLabel(w);
	slimFox_->setFixedSize(22, 22);
	col->addWidget(slimFox_, 0, Qt::AlignHCenter);
	slimDot_ = new Dot(8, w);
	col->addWidget(slimDot_, 0, Qt::AlignHCenter);
	slimTime_ = makeLabel(QString(), "slimTime", w);
	slimTime_->setAlignment(Qt::AlignCenter);
	col->addWidget(slimTime_, 0, Qt::AlignHCenter);
	auto line = [w, col] {
		auto *l = new QFrame(w);
		l->setObjectName(QStringLiteral("hline"));
		l->setFixedSize(36, 1);
		col->addWidget(l, 0, Qt::AlignHCenter);
	};
	line();
	slimScenes_ = new QVBoxLayout();
	slimScenes_->setSpacing(8);
	col->addLayout(slimScenes_);
	line();
	slimActions_ = new QVBoxLayout();
	slimActions_->setSpacing(8);
	col->addLayout(slimActions_);
	col->addStretch(1);
	slimExpand_ = makeIconButton(QStringLiteral("sidebar"), T("Dock.Slim.Expand"), w, 36);
	connect(slimExpand_, &QToolButton::clicked, this, [this] {
		// A slim dock can't grow by itself inside OBS: float it at the standard width.
		if (QDockWidget *d = dockOf(this)) {
			d->setFloating(true);
			d->resize(380, qMax(d->height(), 640));
		}
	});
	col->addWidget(slimExpand_, 0, Qt::AlignHCenter);
	return w;
}

void BluFoxDock::buildMenu()
{
	menu_->clear();
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	const ChannelSummary &summary = BluFoxApi::instance().summary();
	const QColor ic = colors_.text2;
	if (signedIn && summary.valid && summary.canTitle)
		menu_->addAction(lineIconSet(QStringLiteral("pencil"), ic), T("Menu.StreamInfo"), this,
				 &BluFoxDock::openStreamInfo);
	menu_->addAction(lineIconSet(QStringLiteral("grid"), ic), T("Menu.EditActions"), this,
			 &BluFoxDock::openActionsEditor);
	if (live_)
		menu_->addAction(lineIconSet(QStringLiteral("wifi"), ic), T("Menu.Health"), this,
				 [this] { showSheet(Sheet::Health); });
	menu_->addAction(lineIconSet(QStringLiteral("rec"), ic), T("Menu.Recording"), this,
			 [this] { showSheet(Sheet::Recording); });
	menu_->addAction(lineIconSet(QStringLiteral("keyboard"), ic), T("Menu.Hotkeys"), this,
			 [this] { showSheet(Sheet::Hotkeys); });
	QAction *mini = menu_->addAction(lineIconSet(QStringLiteral("pin"), ic), T("Menu.MiniBar"), this,
					 [this] { MiniBar::toggle(this); });
	mini->setCheckable(true);
	mini->setChecked(MiniBar::isOpen());
	menu_->addAction(lineIconSet(QStringLiteral("chat"), ic), T("Menu.ChatWindow"), this,
			 [this] { ChatWindow::showWindow(this); });
	menu_->addSeparator();
	menu_->addAction(lineIconSet(QStringLiteral("gear"), ic), T("Menu.Settings"), this, [this] { openSettings(); });
	// The internet check uses the Twitch key; it can't run next to a stream.
	if (!live_)
		menu_->addAction(lineIconSet(QStringLiteral("wifi"), ic), T("Menu.TestInternet"), this,
				 [this] { openWizard(2); });
	// Only while BluFox Live is available to this connection; otherwise hidden.
	if (SceneBuilderDialog::available())
		menu_->addAction(lineIconSet(QStringLiteral("layers"), ic), T("Menu.BuildScenes"), this,
				 [this] { SceneBuilderDialog::showBuilder(window()); });
	menu_->addAction(lineIconSet(QStringLiteral("refresh"), ic), T("Menu.RunSetup"), this,
			 [this] { openWizard(0); });
	UpdateCheck &uc = UpdateCheck::instance();
	Updater &up = Updater::instance();
	if (uc.hasUpdate()) {
		const QString version = UpdateCheck::displayVersion(uc.latestTag());
		if (!Updater::supported()) {
			menu_->addAction(lineIconSet(QStringLiteral("ext"), ic), T("Menu.UpdateLink").arg(version),
					 this, [url = uc.releaseUrl()] { openHttpsLink(url); });
		} else if (!live_ && up.block() == UpdateBlock::None &&
			   (up.state() == Updater::State::Idle || up.state() == Updater::State::Failed)) {
			// Never while streaming or recording: then it's not offered here,
			// and the dock and Settings say why.
			menu_->addAction(lineIconSet(QStringLiteral("download"), ic), T("Menu.Update").arg(version),
					 this, [tag = uc.latestTag()] { Updater::instance().start(tag); });
		}
	}
	menu_->addSeparator();
	menu_->addAction(lineIconSet(QStringLiteral("ext"), ic), T("Menu.Help"), this,
			 [] { openHttpsLink(QString::fromLatin1(kHelpUrl)); });
	if (signedIn) {
		menu_->addAction(lineIconSet(QStringLiteral("globe"), ic), T("Menu.OpenBluFox"), this,
				 [] { openHttpsLink(BluFoxApi::dashboardUrl()); });
		menu_->addAction(lineIconSet(QStringLiteral("x"), ic), T("Menu.Disconnect"), this,
				 [] { BluFoxApi::instance().signOut(); });
	} else {
		menu_->addAction(lineIconSet(QStringLiteral("plus"), ic), T("Dock.Connect"), this, &BluFoxDock::signIn);
	}
}

void BluFoxDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	dockVisible_ = true;
	refreshLayout();
	updateChatPolling();
	updateQueuePolling();
	snapshotTimer_.start();
	QTimer::singleShot(0, this, &BluFoxDock::takeSnapshots);
}

void BluFoxDock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	dockVisible_ = false;
	snapshotTimer_.stop();
	updateChatPolling();
	updateQueuePolling();
}

void BluFoxDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	refreshLayout();
	if (sheet_->isVisible()) {
		scrim_->setGeometry(livePage_->rect());
		const int h = sheet_->sizeHint().height();
		sheet_->setGeometry(12, qMax(12, (livePage_->height() - h) / 2), livePage_->width() - 24, h);
	}
}

void BluFoxDock::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && sheet_->isVisible()) {
		closeSheet(); // Escape keeps streaming
		return;
	}
	if (event->key() == Qt::Key_Escape && openSheet_ != Sheet::None) {
		showSheet(Sheet::None);
		return;
	}
	// 1 to 9: the scenes, as the tiles show (not while typing).
	const bool typing = qobject_cast<QLineEdit *>(QApplication::focusWidget()) != nullptr;
	if (!typing && event->modifiers() == Qt::NoModifier && event->key() >= Qt::Key_1 && event->key() <= Qt::Key_9) {
		const int i = event->key() - Qt::Key_1;
		if (i < sceneNames_.size()) {
			sceneClicked(sceneNames_[i], tab_ == Tab::Scenes);
			return;
		}
	}
	QWidget::keyPressEvent(event);
}

// --- tabs and sizes -----------------------------------------------------------

void BluFoxDock::showTab(Tab tab)
{
	if (tab == Tab::Chat && chatDocked_)
		tab = Tab::Live;
	tab_ = tab;
	tabs_->setCurrent(tab == Tab::Scenes ? QStringLiteral("scenes")
					     : (tab == Tab::Chat ? QStringLiteral("chat")
								 : (tab == Tab::Activity ? QStringLiteral("activity")
											 : QStringLiteral("live"))));
	pages_->setCurrentWidget(tab == Tab::Scenes
					 ? scenesPage_
					 : (tab == Tab::Chat ? static_cast<QWidget *>(chat_)
							     : (tab == Tab::Activity ? activityPage_ : livePage_)));
	if (tab == Tab::Chat)
		chat_->markRead();
	emit chat_->unreadChanged(chat_->unread());
	if (tab == Tab::Activity) {
		activitySeen_ = int(eventList(LiveService::instance().queue(), EventFilter::All).size());
		tabs_->setBadge(QStringLiteral("activity"), 0);
	}
	if (tab == Tab::Scenes) {
		scenesDirty_ = true;
		SceneSync &sync = SceneSync::instance();
		if (sync.scenesBuilt() && BluFoxApi::instance().liveAvailable())
			sync.fetch();
		refreshScenesTab();
	}
	updateChatPolling();
	updateQueuePolling();
	QTimer::singleShot(0, this, &BluFoxDock::takeSnapshots);
}

void BluFoxDock::setChatDocked(bool docked)
{
	chatDocked_ = docked;
	tabs_->setTabVisible(QStringLiteral("chat"), !docked);
	if (docked && tab_ == Tab::Chat)
		showTab(Tab::Live);
	updateChatPolling();
}

void BluFoxDock::scenesChanged()
{
	scenesDirty_ = true;
	refresh();
	QTimer::singleShot(0, this, &BluFoxDock::takeSnapshots);
}

void BluFoxDock::obsEvent(enum obs_frontend_event event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		recordingSince_ = QDateTime::currentMSecsSinceEpoch();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		recordingSince_ = 0;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_SAVED: {
		const QString file = obsctl::lastReplay();
		if (!file.isEmpty())
			savedReplays_.insert(savedReplays_.begin(), {file, QDateTime::currentMSecsSinceEpoch()});
		if (savedReplays_.size() > 20)
			savedReplays_.resize(20);
		// "Also make a Twitch clip": only while live and when clips work.
		const ChannelSummary &s = BluFoxApi::instance().summary();
		if (Config::instance().replayAlsoClip && live_ && s.valid && s.canClip)
			BluFoxApi::instance().createClip();
		flash(T("Recording.Saved"));
		break;
	}
	default:
		break;
	}
	scenesDirty_ = true;
	refresh();
	if (openSheet_ == Sheet::Recording)
		refreshRecordingSheet();
}

void BluFoxDock::refreshLayout()
{
	const int w = width();
	const Size size = w < kSlimBelow ? Size::Slim : (w >= kWideFrom ? Size::Wide : Size::Standard);
	if (size != size_) {
		size_ = size;
		root_->setCurrentWidget(size == Size::Slim ? slim_ : standard_);
		placeWideParts();
		refresh();
	}
	// The viewers' change leaves the header before anything else would.
	viewersHost_->setVisible(live_ && w >= 300 && !viewers_->text().isEmpty());
}

void BluFoxDock::updateChatPolling()
{
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	const bool window = ChatWindow::current() && ChatWindow::current()->isVisible();
	const bool shown = chatDocked_ || window ||
			   (dockVisible_ && (tab_ == Tab::Chat || (size_ == Size::Wide && phase_ == Phase::During)));
	// While live the list also fills behind the other tabs, for the count on Chat.
	BluFoxApi::instance().setChatActive(signedIn && (shown || (dockVisible_ && live_)));
}

void BluFoxDock::updateQueuePolling()
{
	const bool shown = dockVisible_ && (tab_ == Tab::Activity || (tab_ == Tab::Live && live_));
	// Behind other tabs while live it still counts new events for the badge.
	LiveService::instance().setQueueWanted(dockVisible_ && (shown || live_), shown);
}

void BluFoxDock::changeEvent(QEvent *event)
{
	if (event->type() == QEvent::PaletteChange) {
		// Re-reading the palette inside this event would loop through our own
		// style sheet changes, so do it on the next turn.
		QTimer::singleShot(0, this, &BluFoxDock::applyTheme);
	}
	QWidget::changeEvent(event);
}

void BluFoxDock::applyTheme()
{
	QPalette pal = parentWidget() ? parentWidget()->palette() : QApplication::palette();
	const ThemeColors c = themeColors(pal);
	if (colors_.ember.isValid() && c.background == colors_.background && c.text == colors_.text)
		return;
	colors_ = c;
	setStyleSheet(dockStyleSheet(c));
	menu_->setStyleSheet(menuStyleSheet(c));
	const qreal dpr = devicePixelRatioF();
	more_->setIcon(lineIconSet(QStringLiteral("dots"), c.text2));
	setIconButtonIcon(popOut_, QStringLiteral("external"), c.text2);
	headerFox_->setPixmap(foxMark(20, dpr));
	slimFox_->setPixmap(foxMark(22, dpr));
	setIconButtonIcon(slimExpand_, QStringLiteral("sidebar"), c.text3, 16);
	viewersIcon_->setPixmap(lineIcon(QStringLiteral("eye"), c.text3, 14, dpr));
	// Every icon button gets its icon in the theme's colour; buttons with a
	// colour of their own set it again when they refresh.
	for (QToolButton *b : findChildren<QToolButton *>(QStringLiteral("iconButton")))
		if (!b->property("iconName").toString().isEmpty())
			setIconButtonIcon(b, b->property("iconName").toString(), c.text2);
	tabs_->applyTheme(c);
	chat_->applyTheme(c);
	wideChat_->applyTheme(c);
	info_->setColors(c);
	health_->setColors(c);
	previewTile_->setColors(c);
	programTile_->setColors(c);
	for (SceneTile *t : liveTiles_)
		t->setColors(c);
	for (SceneTile *t : allTiles_)
		t->setColors(c);
	for (ActionTile *t : actionTiles_)
		t->setColors(c);
	for (ActionTile *t : slimActionTiles_)
		t->setColors(c);
	for (EventRow *r : eventRows_)
		r->setColors(c);
	for (EventRow *r : activityRows_)
		r->setColors(c);
	for (auto &entry : rows_) {
		if (entry.second.toggle)
			entry.second.toggle->setColors(c.ember, c.dark ? QColor(0x4a, 0x4f, 0x5e) : c.buttonBorder,
						       c.focus);
	}
	goLive_->setIcon(lineIconSet(QStringLiteral("radio"), c.onEmber));
	goLive_->setIconSize(QSize(17, 17));
	openChat_->setIcon(lineIconSet(QStringLiteral("chat"), c.text));
	end_->setIcon(lineIconSet(QStringLiteral("stop"), c.bad));
	postHighlights_->setIcon(lineIconSet(QStringLiteral("send"), c.onEmber));
	fullRecap_->setIcon(lineIconSet(QStringLiteral("bars"), c.text));
	switch_->setIcon(lineIconSet(QStringLiteral("redo"), c.onEmber));
	scenesUpdate_->setIcon(lineIconSet(QStringLiteral("send"), c.onEmber));
	scenesBuild_->setIcon(lineIconSet(QStringLiteral("layers"), c.text));
	queueSkip_->setIcon(lineIconSet(QStringLiteral("skip"), c.text2));
	queueTest_->setIcon(lineIconSet(QStringLiteral("zap"), c.text2));
	momentScene_->setIcon(lineIconSet(QStringLiteral("redo"), c.onEmber));
	momentShout_->setIcon(lineIconSet(QStringLiteral("megaphone"), c.text));
	momentThank_->setIcon(lineIconSet(QStringLiteral("heart"), c.text));
	momentFollowers_->setIcon(lineIconSet(QStringLiteral("shield"), c.text));
	setIconButtonIcon(momentClose_, QStringLiteral("x"), c.text2, 14);
	replaySave_->setIcon(lineIconSet(QStringLiteral("bookmark"), c.onEmber));
	for (Switch *s : {replaySwitch_, replayClip_})
		s->setColors(c.ember, c.dark ? QColor(0x4a, 0x4f, 0x5e) : c.buttonBorder, c.focus);
	scenesDirty_ = true;
	overlaysKey_.clear();
	refresh();
	refreshActivity();
	refreshActionsEditor();
}

QString BluFoxDock::formatNumber(int n) const
{
	return QLocale(QString::fromUtf8(obs_get_locale())).toString(n);
}

std::vector<Platform> BluFoxDock::streamPlatforms() const
{
	// The platforms this stream goes to (or would, before going live).
	std::vector<Platform> out;
	const Config &cfg = Config::instance();
	for (const OutputStatus &s : OutputManager::instance().statuses()) {
		bool on = false;
		if (live_)
			on = s.state != OutputState::Off && s.state != OutputState::Error;
		else if (s.isMain)
			on = cfg.mainWithGoLive && !s.notSetUp;
		else if (const Destination *d = cfg.find(s.id))
			on = d->enabled && d->startWithObs && cfg.hasKey(d->id);
		if (on && s.platform != Platform::Custom && std::find(out.begin(), out.end(), s.platform) == out.end())
			out.push_back(s.platform);
	}
	return out;
}

QString BluFoxDock::viewersText() const
{
	const ChannelSummary &s = BluFoxApi::instance().summary();
	if (!BluFoxApi::instance().isSignedIn() || !s.valid || s.viewers < 0)
		return QString();
	QString text = QStringLiteral("<b>%1</b>").arg(formatNumber(s.viewers));
	// The change over the last ten minutes, in green when it grew.
	if (viewerHistory_.size() >= 2) {
		const int delta = s.viewers - viewerHistory_.front().second;
		if (delta != 0)
			text += QStringLiteral(" <span style=\"color:%1;font-size:11px;font-weight:600\">%2%3</span>")
					.arg(delta > 0 ? colors_.ok.name() : colors_.text3.name(),
					     delta > 0 ? QStringLiteral("+") : QStringLiteral("\u2212"),
					     formatNumber(qAbs(delta)));
	}
	return text;
}

// --- refresh ------------------------------------------------------------------

void BluFoxDock::refresh()
{
	if (!colors_.ember.isValid())
		return;
	OutputManager &om = OutputManager::instance();
	const QVector<OutputStatus> statuses = om.statuses();
	bool live = false;
	for (const OutputStatus &s : statuses)
		if (active(s.state))
			live = true;
	if (live != live_) {
		live_ = live;
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		if (live) {
			// The stream starts: the control panel, a fresh recap.
			recap_.start(now);
			previousPeak_ = Config::instance().lastPeakViewers;
			startViewers_ = -1;
			viewerHistory_.clear();
			momentDismissed_.clear();
			phase_ = Phase::During;
		} else {
			// It ended: the numbers and the moments, until the next stream.
			recap_.end(now);
			Config &cfg = Config::instance();
			cfg.lastStreamEndedAt = now;
			cfg.lastStreamSeconds = recap_.seconds();
			if (recap_.peakViewers() >= 0)
				cfg.lastPeakViewers = recap_.peakViewers();
			cfg.save();
			phase_ = recap_.seconds() >= 60 ? Phase::After : Phase::Before;
			highlightsPosted_ = false;
			// BluFox's own numbers for this stream (its statistics close the
			// stream a little after the last output stops: ask twice).
			if (phase_ == Phase::After) {
				QTimer::singleShot(5000, this, [] { LiveService::instance().refreshRecap(); });
				QTimer::singleShot(60000, this, [] { LiveService::instance().refreshRecap(); });
			}
			if (sheet_->isVisible())
				closeSheet();
		}
		updateChatPolling();
		updateQueuePolling();
		if (openSheet_ == Sheet::Health && !live)
			showSheet(Sheet::None);
		showTab(Tab::Live);
	}
	readScenes();
	refreshHeader();
	refreshLive(statuses);
	if (tab_ == Tab::Scenes)
		refreshScenesTab();
	refreshSlim();
	if (openSheet_ == Sheet::Health)
		refreshHealthSheet(statuses);
}

void BluFoxDock::refreshHeader()
{
	const qint64 since = OutputManager::instance().liveSinceMs();
	if (live_) {
		const QString time = QString::fromStdString(
			formatClock(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0));
		statusPill_->setText(QStringLiteral("<span style=\"color:#ff3b4a\">\u25CF</span>&nbsp;%1&nbsp;"
						    "<span style=\"font-weight:600;color:%2\">%3</span>")
					     .arg(T("Dock.LivePill"),
						  colors_.dark ? QStringLiteral("#ffb3b8") : colors_.bad.name(), time));
		statusPill_->setAccessibleName(T("Dock.LiveFor").arg(time));
	} else {
		statusPill_->setText(QStringLiteral("<span style=\"color:%1\">\u25CF</span>&nbsp;%2")
					     .arg(colors_.idle.name(), T("Dock.Offline")));
		statusPill_->setAccessibleName(T("Dock.Offline"));
	}
	if (statusPill_->property("live").toBool() != live_) {
		statusPill_->setProperty("live", live_);
		repolish(statusPill_);
	}
	const QString v = live_ ? viewersText() : QString();
	viewers_->setText(v);
	const ChannelSummary &s = BluFoxApi::instance().summary();
	viewersHost_->setAccessibleName(s.viewers >= 0 ? T("Dock.Viewers").arg(formatNumber(s.viewers)) : QString());
	viewersHost_->setVisible(live_ && width() >= 300 && !v.isEmpty());
}

void BluFoxDock::refreshSlim()
{
	if (size_ != Size::Slim)
		return;
	const qint64 since = OutputManager::instance().liveSinceMs();
	slimDot_->setColor(live_ ? QColor(0xff, 0x3b, 0x4a) : colors_.idle);
	if (live_) {
		const qint64 secs = since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0;
		slimTime_->setText(
			QStringLiteral("%1:%2").arg(secs / 3600).arg((secs / 60) % 60, 2, 10, QLatin1Char('0')));
	} else {
		slimTime_->setText(QString());
	}
	slimTime_->setVisible(live_);
	// Scenes 1 to 5 as numbers, the one on air in coral.
	const QStringList names = sceneNames_.mid(0, 5);
	if (int(slimSceneButtons_.size()) != names.size()) {
		for (QPushButton *b : slimSceneButtons_)
			b->deleteLater();
		slimSceneButtons_.clear();
		for (int i = 0; i < names.size(); ++i) {
			auto *b = new QPushButton(QString::number(i + 1), slim_);
			b->setObjectName(QStringLiteral("slimScene"));
			b->setFixedSize(44, 44);
			b->setCursor(Qt::PointingHandCursor);
			b->setFocusPolicy(Qt::StrongFocus);
			keyboardFocusRing(b);
			connect(b, &QPushButton::clicked, this, [this, i] {
				if (i < sceneNames_.size())
					sceneClicked(sceneNames_[i], false);
			});
			slimScenes_->addWidget(b, 0, Qt::AlignHCenter);
			slimSceneButtons_.push_back(b);
		}
	}
	for (int i = 0; i < names.size(); ++i) {
		QPushButton *b = slimSceneButtons_[size_t(i)];
		describe(b, names[i], T("Scenes.TileTip").arg(names[i]).arg(i + 1));
		const bool current = names[i] == programScene_;
		if (b->property("current").toBool() != current) {
			b->setProperty("current", current);
			repolish(b);
		}
	}
	// The first five quick actions as icons.
	std::vector<QuickAction> acts;
	for (const QuickAction a : QuickRunner::instance().layout().chosen)
		if (QuickRunner::instance().canRun(a) && acts.size() < 5)
			acts.push_back(a);
	if (slimActionTiles_.size() != acts.size()) {
		for (ActionTile *t : slimActionTiles_)
			t->deleteLater();
		slimActionTiles_.clear();
		for (size_t i = 0; i < acts.size(); ++i) {
			auto *t = new ActionTile(slim_);
			t->setFixedSize(44, 44);
			t->setColors(colors_);
			slimActions_->addWidget(t, 0, Qt::AlignHCenter);
			slimActionTiles_.push_back(t);
		}
	}
	for (size_t i = 0; i < acts.size(); ++i) {
		ActionTile *t = slimActionTiles_[i];
		const QuickAction a = acts[i];
		const QuickActionInfo &info = quickActionInfo(a);
		t->set(QString::fromLatin1(info.icon), QString(), QString(), QString());
		describe(t, T(info.labelKey));
		t->setActive(QuickRunner::instance().isActive(a));
		t->disconnect(this);
		connect(t, &ActionTile::clicked, this, [a] { QuickRunner::instance().run(a); });
	}
}

// --- actions --------------------------------------------------------------------

void BluFoxDock::popOut()
{
	if (QDockWidget *d = dockOf(this)) {
		const bool floating = !d->isFloating();
		d->setFloating(floating);
		if (floating)
			d->resize(qMax(d->width(), 400), qMax(d->height(), 760));
	}
}

void BluFoxDock::goLive()
{
	// First the scene to start on, then OBS's own stream and every switched-on
	// platform together.
	Config &cfg = Config::instance();
	if (!cfg.startScene.isEmpty() && sceneNames_.contains(cfg.startScene))
		obsctl::setProgramScene(cfg.startScene);
	const MainStreamInfo main = OutputManager::instance().mainStream();
	if (cfg.mainWithGoLive && main.streamConfigured) {
		// The platforms switched on start with it (OutputManager::onMainStarted).
		obs_frontend_streaming_start();
		return;
	}
	for (const Destination &d : cfg.destinations)
		if (d.enabled && d.startWithObs && cfg.hasKey(d.id))
			OutputManager::instance().start(d.id);
}

void BluFoxDock::askEndStream()
{
	QStringList names;
	for (const OutputStatus &s : OutputManager::instance().statuses())
		if (s.state != OutputState::Off)
			names << (s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name);
	const int n = qMax(1, static_cast<int>(names.size()));
	sheetTitle_->setText(n == 1 ? T("Dock.End.AskOne").arg(names.value(0))
				    : (n == 2 ? T("Dock.End.AskTwo") : T("Dock.End.AskMany").arg(n)));
	QString text = n == 1 ? T("Dock.End.StopsOne").arg(names.value(0))
			      : T("Dock.End.StopsMany").arg(joinNames(names));
	if (obs_frontend_recording_active())
		text += QLatin1Char(' ') + T("Dock.End.RecordingKeeps");
	sheetText_->setText(text);
	sheet_->setAccessibleDescription(sheetTitle_->text() + QLatin1Char(' ') + text);
	focusBeforeSheet_ = QApplication::focusWidget();
	if (tab_ != Tab::Live)
		showTab(Tab::Live);
	scrim_->setGeometry(livePage_->rect());
	scrim_->show();
	scrim_->raise();
	const int w = livePage_->width() - 24;
	sheet_->setFixedWidth(w);
	const int h = sheet_->sizeHint().height();
	sheet_->setGeometry(12, qMax(12, (livePage_->height() - h) / 2), w, h);
	sheet_->show();
	sheet_->raise();
	// Keep streaming is the easy way out, so it has the focus.
	sheetKeep_->setFocus();
}

void BluFoxDock::closeSheet()
{
	sheet_->hide();
	scrim_->hide();
	if (focusBeforeSheet_)
		focusBeforeSheet_->setFocus();
	else if (end_->isVisible())
		end_->setFocus();
}

void BluFoxDock::openSettings(const QString &editId)
{
	SettingsDialog::showSettings(window(), editId);
}

void BluFoxDock::openWizard(int step)
{
	SetupWizard::showWizard(window(), step);
}

void BluFoxDock::signIn()
{
	SetupWizard::showConnect(window());
}

void BluFoxDock::flash(const QString &text)
{
	if (text.isEmpty())
		return;
	feedback_->setText(text);
	feedback_->setAccessibleDescription(text);
	feedback_->show();
	bar_->show();
	feedbackTimer_.start(4000);
}

// ---------------------------------------------------------------------------

ChatDockWidget::ChatDockWidget(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAttribute(Qt::WA_StyledBackground, true);
	setAccessibleName(T("Chat.DockTitle"));
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	panel_ = new ChatPanel(ChatPanel::Mode::Dock, this);
	layout->addWidget(panel_);
	connect(panel_, &ChatPanel::connectRequested, this, [this] { SetupWizard::showConnect(window()); });
	applyTheme();
}

void ChatDockWidget::applyTheme()
{
	QPalette pal = parentWidget() ? parentWidget()->palette() : QApplication::palette();
	const ThemeColors c = themeColors(pal);
	if (colors_.ember.isValid() && c.background == colors_.background && c.text == colors_.text)
		return;
	colors_ = c;
	setStyleSheet(dockStyleSheet(c));
	panel_->applyTheme(c);
}

void ChatDockWidget::changeEvent(QEvent *event)
{
	if (event->type() == QEvent::PaletteChange)
		QTimer::singleShot(0, this, &ChatDockWidget::applyTheme);
	QWidget::changeEvent(event);
}

void ChatDockWidget::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	panel_->markRead();
}

void ChatDockWidget::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
}

} // namespace blufox
