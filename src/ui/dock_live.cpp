// SPDX-License-Identifier: GPL-2.0-or-later
// The Live tab: before the stream a checklist (P5-Journey, left), while live
// the cockpit (P5-Cockpit), after it the recap (P5-Journey, right).
#include "dock.hpp"
#include "dock_internal.hpp"
#include "dock_windows.hpp"
#include "i18n.hpp"
#include "quick_runner.hpp"
#include "scene_builder.hpp"
#include "widgets.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/live_service.hpp"
#include "../net/update_check.hpp"
#include "../net/updater.hpp"
#include "../scenes/obs_control.hpp"
#include "../scenes/scene_sync.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QCheckBox>
#include <QDateTime>
#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QPainter>

namespace blufox {

using namespace dock;

QWidget *BluFoxDock::buildLivePage()
{
	auto *page = new QWidget(this);
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);
	liveStack_ = new QStackedWidget(page);
	outer->addWidget(liveStack_, 1);

	liveHome_ = new QWidget(liveStack_);
	auto *home = new QVBoxLayout(liveHome_);
	home->setContentsMargins(0, 0, 0, 0);
	home->setSpacing(0);

	// One column that scrolls as a whole when it must (a short dock); the
	// main buttons stay pinned below it.
	scroll_ = new QScrollArea(liveHome_);
	scroll_->setWidgetResizable(true);
	scroll_->setFrameShape(QFrame::NoFrame);
	scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll_);
	content->setObjectName(QStringLiteral("scrollContent"));
	scroll_->setWidget(content);
	auto *columns = new QHBoxLayout(content);
	columns->setContentsMargins(14, 14, 14, 14);
	columns->setSpacing(16);
	leftCol_ = new QWidget(content);
	auto *col = new QVBoxLayout(leftCol_);
	col->setContentsMargins(0, 0, 0, 0);
	col->setSpacing(14);
	columns->addWidget(leftCol_, 115);
	rightCol_ = new QWidget(content);
	rightLayout_ = new QVBoxLayout(rightCol_);
	rightLayout_->setContentsMargins(0, 0, 0, 0);
	rightLayout_->setSpacing(14);
	rightCol_->hide();
	columns->addWidget(rightCol_, 100);
	QWidget *host = leftCol_;

	// Before: "Ready to go live" and when the last stream was.
	beforeHead_ = new QWidget(host);
	auto *bh = new QVBoxLayout(beforeHead_);
	bh->setContentsMargins(0, 0, 0, 0);
	bh->setSpacing(3);
	beforeTitle_ = makeLabel(T("Live.Ready"), "pageTitle", beforeHead_, true);
	beforeSub_ = makeLabel(QString(), "pageNote", beforeHead_, true);
	bh->addWidget(beforeTitle_);
	bh->addWidget(beforeSub_);
	col->addWidget(beforeHead_);

	// After: "Good stream" and the numbers.
	after_ = new QWidget(host);
	buildAfter(after_, col);

	info_ = new InfoLine(host);
	connect(info_, &InfoLine::editClicked, this, &BluFoxDock::openStreamInfo);
	col->addWidget(info_);

	noticeLayout_ = new QVBoxLayout();
	notice_ = new Notice(host);
	notice_->hide();
	noticeLayout_->addWidget(notice_);
	col->addLayout(noticeLayout_);

	before_ = new QWidget(host);
	buildBefore(before_, col);
	during_ = new QWidget(host);
	buildDuring(during_, col);

	col->addStretch(1);

	// The wide right column: activity, health, chat.
	wideActivityHead_ = new SectionHead(T("Tab.Activity"), rightCol_);
	wideActivityHead_->setLink(T("Live.Open"));
	connect(wideActivityHead_, &SectionHead::linkClicked, this, [this] { showTab(Tab::Activity); });
	rightLayout_->addWidget(wideActivityHead_);
	wideChatHead_ = new SectionHead(T("Tab.Chat"), rightCol_);
	wideChatHead_->setLink(T("Live.PopOut"));
	connect(wideChatHead_, &SectionHead::linkClicked, this, [this] { ChatWindow::showWindow(this); });
	wideChat_ = new ChatPanel(ChatPanel::Mode::Column, rightCol_);
	wideChat_->setObjectName(QStringLiteral("wideChat"));
	wideChat_->setMinimumHeight(140);
	connect(wideChat_, &ChatPanel::connectRequested, this, &BluFoxDock::signIn);
	// Room left over goes to the chat, or below everything when there is none.
	rightLayout_->addStretch(0);
	home->addWidget(scroll_, 1);

	// The pinned bar: Go live before, Open chat and End stream while live,
	// the recap's buttons after.
	bar_ = new QFrame(liveHome_);
	bar_->setObjectName(QStringLiteral("pinnedBar"));
	auto *bl = new QVBoxLayout(bar_);
	bl->setContentsMargins(14, 12, 14, 14);
	bl->setSpacing(8);
	// Answers to what was just pressed ("Poll started", "Connect BluFox
	// again to use this"), above the buttons where they are always seen.
	feedback_ = makeLabel(QString(), "feedback", bar_, true);
	feedback_->setAccessibleName(T("Dock.Feedback"));
	feedback_->setAlignment(Qt::AlignCenter);
	feedback_->hide();
	feedbackTimer_.setSingleShot(true);
	connect(&feedbackTimer_, &QTimer::timeout, this, [this] {
		feedback_->hide();
		refresh();
	});
	bl->addWidget(feedback_);
	goLive_ = makeButton(T("Dock.GoLive"), "primary", 48, bar_, QStringLiteral("radio"));
	goLive_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(goLive_, T("Dock.GoLive"), T("Dock.GoLive.Tip"));
	connect(goLive_, &QPushButton::clicked, this, &BluFoxDock::goLive);
	bl->addWidget(goLive_);
	goLiveHint_ = makeLabel(QString(), "hint", bar_, true);
	goLiveHint_->setAlignment(Qt::AlignCenter);
	bl->addWidget(goLiveHint_);
	addPlatform_ = makeButton(T("Dock.AddPlatform"), "primary", 48, bar_);
	addPlatform_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(addPlatform_, &QPushButton::clicked, this, [this] { openWizard(1); });
	bl->addWidget(addPlatform_);
	liveButtons_ = new QWidget(bar_);
	auto *lb = new QHBoxLayout(liveButtons_);
	lb->setContentsMargins(0, 0, 0, 0);
	lb->setSpacing(8);
	openChat_ = makeButton(T("Live.OpenChat"), "secondary", 40, liveButtons_, QStringLiteral("chat"));
	openChat_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(openChat_, T("Live.OpenChat"), T("Live.OpenChat.Tip"));
	connect(openChat_, &QPushButton::clicked, this, [this] { ChatWindow::showWindow(this); });
	end_ = makeButton(T("Dock.End"), "endQuiet", 40, liveButtons_, QStringLiteral("stop"));
	describe(end_, T("Dock.End"), T("Dock.End.Tip"));
	connect(end_, &QPushButton::clicked, this, &BluFoxDock::askEndStream);
	lb->addWidget(openChat_, 1);
	lb->addWidget(end_);
	bl->addWidget(liveButtons_);
	postHighlights_ = makeButton(T("Recap.PostHighlights"), "primary", 44, bar_, QStringLiteral("send"));
	postHighlights_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(postHighlights_, &QPushButton::clicked, this, [this] {
		QVector<Highlight> list;
		for (const StreamRecap::Moment &m : recap_.moments()) {
			const QString title = m.kind == "raid"
						      ? T("Recap.RaidFrom").arg(QString::fromStdString(m.title))
						      : QString::fromStdString(m.title);
			list.push_back({QString::fromStdString(m.kind), recap_.momentAt(m), title});
		}
		if (list.isEmpty())
			return;
		highlightsPosting_ = true;
		postHighlights_->setEnabled(false);
		LiveService::instance().postHighlights(list);
	});
	bl->addWidget(postHighlights_);
	fullRecap_ = makeButton(T("Recap.Full"), "secondary", 40, bar_, QStringLiteral("bars"));
	fullRecap_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(fullRecap_, &QPushButton::clicked, this, [] { openHttpsLink(BluFoxApi::dashboardUrl()); });
	bl->addWidget(fullRecap_);
	newStream_ = makeButton(T("Recap.Done"), "quiet", 36, bar_);
	newStream_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(newStream_, T("Recap.Done"), T("Recap.Done.Tip"));
	connect(newStream_, &QPushButton::clicked, this, [this] {
		phase_ = Phase::Before;
		refresh();
	});
	bl->addWidget(newStream_);
	home->addWidget(bar_);
	liveStack_->addWidget(liveHome_);

	actionsSheet_ = buildActionsSheet();
	infoSheet_ = buildStreamInfoSheet();
	healthSheet_ = buildHealthSheet();
	recordSheet_ = buildRecordingSheet();
	hotkeysSheet_ = buildHotkeysSheet();
	for (QWidget *w : {actionsSheet_, infoSheet_, healthSheet_, recordSheet_, hotkeysSheet_})
		liveStack_->addWidget(w);

	// End stream asks once: the only confirm in the dock.
	scrim_ = new QWidget(page);
	scrim_->setObjectName(QStringLiteral("scrim"));
	scrim_->setAttribute(Qt::WA_StyledBackground, true);
	scrim_->hide();
	sheet_ = new QFrame(page);
	sheet_->setObjectName(QStringLiteral("sheet"));
	sheet_->setAccessibleName(T("Dock.End"));
	auto *sl = new QVBoxLayout(sheet_);
	sl->setContentsMargins(18, 18, 18, 18);
	sl->setSpacing(12);
	sheetTitle_ = makeLabel(QString(), "sheetTitle", sheet_, true);
	sheetText_ = makeLabel(QString(), "sheetText", sheet_, true);
	sheetEnd_ = makeButton(T("Dock.End"), "danger", 44, sheet_);
	sheetKeep_ = makeButton(T("Dock.KeepStreaming"), "secondary", 44, sheet_);
	sl->addWidget(sheetTitle_);
	sl->addWidget(sheetText_);
	sl->addWidget(sheetEnd_);
	sl->addWidget(sheetKeep_);
	sheet_->hide();
	connect(sheetKeep_, &QPushButton::clicked, this, &BluFoxDock::closeSheet);
	connect(sheetEnd_, &QPushButton::clicked, this, [this] {
		closeSheet();
		// OBS's own stream and every platform stop together. Recording is
		// OBS's own and is never stopped here.
		if (obs_frontend_streaming_active())
			obs_frontend_streaming_stop();
		OutputManager::instance().stopAll();
	});
	return page;
}

void BluFoxDock::buildBefore(QWidget *host, QVBoxLayout *col)
{
	auto *l = new QVBoxLayout(host);
	l->setContentsMargins(0, 0, 0, 0);
	l->setSpacing(14);

	// "Before you start": only checks the plugin can really make.
	checksHead_ = new SectionHead(T("Live.BeforeYouStart"), host);
	l->addWidget(checksHead_);
	QVBoxLayout *cl = nullptr;
	checksCard_ = makeCard(host, &cl, 0, 0);
	checksCard_->setObjectName(QStringLiteral("checkCard"));
	scenesCheck_ = new CheckRow(checksCard_);
	devicesCheck_ = new CheckRow(checksCard_);
	connectCheck_ = new CheckRow(checksCard_);
	speedCheck_ = new CheckRow(checksCard_);
	testCheck_ = new CheckRow(checksCard_);
	hotkeysCheck_ = new CheckRow(checksCard_);
	for (CheckRow *r : {scenesCheck_, devicesCheck_, connectCheck_, speedCheck_, testCheck_, hotkeysCheck_}) {
		r->hide();
		cl->addWidget(r);
	}
	l->addWidget(checksCard_);

	streamTo_ = new SectionHead(T("Home.StreamTo"), host);
	l->addWidget(streamTo_);
	beforeRowsHost_ = new QVBoxLayout();
	beforeRowsHost_->setSpacing(0);
	list_ = new QFrame(host);
	list_->setObjectName(QStringLiteral("platformList"));
	list_->setAccessibleName(T("Home.StreamTo"));
	rowsLayout_ = new QVBoxLayout(list_);
	rowsLayout_->setContentsMargins(0, 0, 0, 0);
	rowsLayout_->setSpacing(0);
	beforeRowsHost_->addWidget(list_);
	l->addLayout(beforeRowsHost_);

	emptyCard_ = new QFrame(host);
	emptyCard_->setObjectName(QStringLiteral("card"));
	auto *ec = new QVBoxLayout(emptyCard_);
	ec->setContentsMargins(16, 18, 16, 18);
	ec->setSpacing(8);
	emptyTitle_ = makeLabel(QString(), "emptyTitle", emptyCard_, true);
	emptyText_ = makeLabel(QString(), "emptyText", emptyCard_, true);
	ec->addWidget(emptyTitle_);
	ec->addWidget(emptyText_);
	emptyCard_->hide();
	l->addWidget(emptyCard_);

	// "Start on": the scene Go live switches to first.
	startOnHead_ = new SectionHead(T("Live.StartOn"), host);
	l->addWidget(startOnHead_);
	startOn_ = new Segmented(host);
	startOn_->setTinted(true);
	startOn_->setAccessibleName(T("Live.StartOn"));
	connect(startOn_, &Segmented::chosen, this, [this](const QString &id) {
		Config &cfg = Config::instance();
		// A second click on the chosen scene: stay on whatever is on air.
		cfg.startScene = cfg.startScene == id ? QString() : id;
		cfg.save();
		refreshStartOn();
		refreshBar(OutputManager::instance().statuses());
	});
	l->addWidget(startOn_);
	col->addWidget(host);
}

void BluFoxDock::buildDuring(QWidget *host, QVBoxLayout *col)
{
	duringLayout_ = new QVBoxLayout(host);
	duringLayout_->setContentsMargins(0, 0, 0, 0);
	duringLayout_->setSpacing(14);

	moment_ = buildMomentCard(host);
	duringLayout_->addWidget(moment_);

	liveScenesHead_ = new SectionHead(T("Tab.Scenes"), host);
	connect(liveScenesHead_, &SectionHead::linkClicked, this, [this] { showTab(Tab::Scenes); });
	duringLayout_->addWidget(liveScenesHead_);
	liveScenes_ = new QWidget(host);
	liveScenes_->setAccessibleName(T("Tab.Scenes"));
	liveScenesGrid_ = new QGridLayout(liveScenes_);
	liveScenesGrid_->setContentsMargins(0, 0, 0, 0);
	liveScenesGrid_->setHorizontalSpacing(10);
	liveScenesGrid_->setVerticalSpacing(12);
	duringLayout_->addWidget(liveScenes_);

	actionsHead_ = new SectionHead(T("Live.QuickActions"), host);
	actionsHead_->setLink(T("Live.Edit"));
	actionsHead_->link()->setAccessibleName(T("Menu.EditActions"));
	connect(actionsHead_, &SectionHead::linkClicked, this, &BluFoxDock::openActionsEditor);
	duringLayout_->addWidget(actionsHead_);
	actionsGrid_ = new QWidget(host);
	actionsGrid_->setAccessibleName(T("Live.QuickActions"));
	actionsLayout_ = new QGridLayout(actionsGrid_);
	actionsLayout_->setContentsMargins(0, 0, 0, 0);
	actionsLayout_->setSpacing(8);
	duringLayout_->addWidget(actionsGrid_);

	health_ = new HealthStrip(host);
	connect(health_, &HealthStrip::clicked, this, [this] { showSheet(Sheet::Health); });
	duringLayout_->addWidget(health_);

	eventBox_ = new QWidget(host);
	eventLayout_ = new QVBoxLayout(eventBox_);
	eventLayout_->setContentsMargins(0, 0, 0, 0);
	eventLayout_->setSpacing(0);
	duringLayout_->addWidget(eventBox_);
	col->addWidget(host);
}

void BluFoxDock::buildAfter(QWidget *host, QVBoxLayout *col)
{
	auto *l = new QVBoxLayout(host);
	l->setContentsMargins(0, 0, 0, 0);
	l->setSpacing(14);
	auto *head = new QVBoxLayout();
	head->setSpacing(3);
	afterTitle_ = makeLabel(T("Recap.Title"), "pageTitle", host, true);
	afterSub_ = makeLabel(QString(), "pageNote", host, true);
	head->addWidget(afterTitle_);
	head->addWidget(afterSub_);
	l->addLayout(head);
	auto *grid = new QGridLayout();
	grid->setSpacing(8);
	statPeak_ = new StatCard(host);
	statFollows_ = new StatCard(host);
	statSubs_ = new StatCard(host);
	statTips_ = new StatCard(host);
	grid->addWidget(statPeak_, 0, 0);
	grid->addWidget(statFollows_, 0, 1);
	grid->addWidget(statSubs_, 1, 0);
	grid->addWidget(statTips_, 1, 1);
	l->addLayout(grid);
	afterNote_ = makeLabel(T("Recap.Counted"), "hint", host, true);
	l->addWidget(afterNote_);
	momentsHead_ = new SectionHead(T("Recap.Moments"), host);
	momentsHead_->setLink(T("Recap.OpenAll"));
	connect(momentsHead_, &SectionHead::linkClicked, this, [] { openHttpsLink(BluFoxApi::dashboardUrl()); });
	l->addWidget(momentsHead_);
	momentsLayout_ = new QVBoxLayout();
	momentsLayout_->setSpacing(8);
	l->addLayout(momentsLayout_);
	momentsEmpty_ = makeLabel(T("Recap.NoMoments"), "hint", host, true);
	l->addWidget(momentsEmpty_);
	col->addWidget(host);
}

// --- refresh ------------------------------------------------------------------

void BluFoxDock::refreshLive(const QVector<OutputStatus> &statuses)
{
	const bool before = phase_ == Phase::Before;
	const bool during = phase_ == Phase::During;
	const bool after = phase_ == Phase::After;
	beforeHead_->setVisible(before);
	before_->setVisible(before);
	during_->setVisible(during);
	after_->setVisible(after);
	info_->setVisible(before || during);
	placeRows();
	refreshInfoLine();
	// The notice first: the Twitch note also names the qualities in the rows.
	refreshNotice(statuses);
	if (before) {
		const Config &cfg = Config::instance();
		if (cfg.lastStreamEndedAt > 0) {
			const QDateTime ended = QDateTime::fromMSecsSinceEpoch(cfg.lastStreamEndedAt);
			const qint64 days = ended.date().daysTo(QDate::currentDate());
			const QString when = days <= 0
						     ? T("Live.Today")
						     : (days == 1 ? T("Live.Yesterday") : T("Live.DaysAgo").arg(days));
			const qint64 m = cfg.lastStreamSeconds / 60;
			const QString length = m >= 60 ? T("Live.HoursMinutes").arg(m / 60).arg(m % 60)
						       : T("Live.Minutes").arg(m);
			beforeSub_->setText(T("Live.LastStream").arg(when, length));
		}
		beforeSub_->setVisible(cfg.lastStreamEndedAt > 0);
		refreshChecks();
		refreshStartOn();
	}
	refreshRows(statuses);
	if (during) {
		refreshMoment();
		refreshLiveScenes();
		refreshActions();
		refreshHealth(statuses);
		refreshEvent();
		refreshWide();
	}
	if (after)
		refreshAfter();
	refreshBar(statuses);
}

void BluFoxDock::refreshInfoLine()
{
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	const bool known = api.isSignedIn() && s.valid;
	info_->setVisible((phase_ != Phase::After) && known);
	if (!known)
		return;
	QStringList meta;
	if (!s.categoryName.isEmpty())
		meta << s.categoryName;
	for (const QString &t : s.tags.mid(0, 1))
		meta << t;
	const QImage art = LiveService::instance().boxArt(s.boxArtUrl);
	info_->set(s.title.isEmpty() ? T("Info.NoTitle") : s.title, meta.join(QStringLiteral(" \u00b7 ")), art,
		   streamPlatforms());
	info_->editButton()->setVisible(s.canTitle);
}

void BluFoxDock::refreshChecks()
{
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &summary = api.summary();
	const Config &cfg = Config::instance();
	SceneSync &sync = SceneSync::instance();

	// The Studio's scenes and OBS's: changes not in OBS yet, or all the same.
	bool scenesShown = false;
	if (SceneBuilderDialog::available()) {
		if (!sync.scenesBuilt()) {
			scenesCheck_->set("opt", T("Home.Build.Title"), T("Home.Build.Text"), colors_);
			scenesCheck_->setAction(T("Home.Build.Action"), "quiet",
						[this] { SceneBuilderDialog::showBuilder(window()); });
			scenesShown = true;
		} else if (scenesKnown_ && sync.layoutOffered()) {
			const ApplyReport r = sync.offeredChanges();
			int changed = 0;
			for (const SceneReport &s : scenes_.perScene)
				if (s.changes > 0)
					++changed;
			QStringList parts;
			for (const QString &k : r.added)
				parts << T("Scenes.New.Added").arg(T(k));
			for (const QString &k : r.removed)
				parts << T("Scenes.New.Removed").arg(T(k));
			if (r.vertical != 0)
				parts << T(r.vertical > 0 ? "Scenes.New.VerticalOn" : "Scenes.New.VerticalOff");
			const QString text = parts.isEmpty() ? T("Scenes.New.Same") : parts.join(QStringLiteral(", "));
			scenesCheck_->set("todo", countText(qMax(1, changed), "Home.Changes.One", "Home.Changes.Many"),
					  text, colors_);
			scenesCheck_->setAction(T("Home.Changes.Action"), "secondary", [this] {
				SceneSync::instance().applyLayout();
				scenesDirty_ = true;
				flash(T("Scenes.New.Applied"));
				refresh();
			});
			scenesShown = true;
		} else if (scenesKnown_ && !scenes_.perScene.isEmpty()) {
			int overlays = 0;
			for (const SceneReport &s : scenes_.perScene)
				overlays += s.overlays;
			scenesCheck_->set("ok", T("Live.ScenesMatch"),
					  T("Live.ScenesMatch.Text")
						  .arg(countText(int(scenes_.perScene.size()), "Live.Scenes.One",
								 "Live.Scenes.Many"),
						       countText(overlays, "Live.Overlays.One", "Live.Overlays.Many")),
					  colors_);
			scenesCheck_->setAction(QString(), "quiet", {});
			scenesShown = true;
		}
	}
	scenesCheck_->setVisible(scenesShown);

	// The mic and camera the scenes use, by their names in OBS.
	if (OutputManager::instance().frontendReady()) {
		const QStringList mics = obsctl::micSources();
		const QStringList cams = obsctl::cameraSources();
		QStringList names;
		if (!mics.isEmpty())
			names << mics.first();
		if (!cams.isEmpty())
			names << cams.first();
		if (!mics.isEmpty() && !cams.isEmpty())
			devicesCheck_->set("ok", T("Live.Devices.Both"), names.join(QStringLiteral(" \u00b7 ")),
					   colors_);
		else if (!mics.isEmpty())
			devicesCheck_->set("ok", T("Live.Devices.Mic"), names.join(QString()), colors_);
		else
			devicesCheck_->set("opt", T("Live.Devices.None"), T("Live.Devices.None.Text"), colors_);
		devicesCheck_->setAction(QString(), "quiet", {});
		devicesCheck_->show();
	} else {
		devicesCheck_->hide();
	}

	// BluFox: chat, clips, markers and alerts (streaming works without it).
	if (!api.isSignedIn()) {
		connectCheck_->set("opt", T("Dock.Connect"), T("Dock.Connect.Sub"), colors_);
		connectCheck_->setAction(T("Home.Connect.Action"), "secondary", [this] { signIn(); });
		connectCheck_->show();
	} else if (LiveService::instance().queueAccess() == QueueAccess::NeedsReconnect) {
		connectCheck_->set("todo", T("Live.Reconnect.Title"), T("Live.Reconnect.Text"), colors_);
		connectCheck_->setAction(T("Home.Connect.Action"), "secondary", [this] { signIn(); });
		connectCheck_->show();
	} else if (summary.valid && !summary.displayName.isEmpty()) {
		connectCheck_->set("ok", T("Home.Twitch.Title"), T("Home.Twitch.Text").arg(summary.displayName),
				   colors_);
		connectCheck_->setAction(QString(), "quiet", {});
		connectCheck_->show();
	} else {
		connectCheck_->hide();
	}

	// The internet test: what the upload carries, measured once.
	if (cfg.uploadKbps > 0) {
		const QString mbps = QString::number(cfg.uploadKbps / 1000.0, 'f', 0);
		speedCheck_->set("ok", T("Home.Speed.Done"),
				 cfg.uploadAtLeast ? T("Home.Speed.AtLeast").arg(mbps)
						   : T("Home.Speed.Measured").arg(mbps),
				 colors_);
		speedCheck_->setAction(T("Home.Speed.Again"), "quiet", [this] { openWizard(2); });
	} else {
		speedCheck_->set("opt", T("Home.Speed.Title"), T("Home.Speed.Text"), colors_);
		speedCheck_->setAction(T("Home.Speed.Action"), "quiet", [this] { openWizard(2); });
	}
	speedCheck_->show();

	// A test alert, through BluFox's queue (it plays in OBS's alert box).
	const QueueView &q = LiveService::instance().queue();
	if (LiveService::instance().supports(LiveFeature::AlertQueue)) {
		const bool noBox = q.valid && q.obsOpen == 0;
		testCheck_->set(noBox ? "todo" : "opt", T("Live.TestAlert"),
				noBox ? T("Live.TestAlert.NoBox") : T("Live.TestAlert.Text"), colors_);
		testCheck_->setAction(T("Live.TestAlert.Action"), "quiet", [] { LiveService::instance().testAlert(); });
		testCheck_->show();
	} else {
		testCheck_->hide();
	}

	// Hotkeys: what is bound in OBS, in a few words.
	QStringList bound;
	for (const QuickAction a : QuickRunner::instance().layout().chosen) {
		const QString hk = QuickRunner::instance().hotkeyText(a);
		if (!hk.isEmpty() && bound.size() < 3)
			bound << QStringLiteral("%1 %2").arg(T(quickActionInfo(a).labelKey), hk);
	}
	hotkeysCheck_->set(bound.isEmpty() ? "opt" : "ok", T("Live.Hotkeys"),
			   bound.isEmpty() ? T("Live.Hotkeys.None") : bound.join(QStringLiteral(" \u00b7 ")), colors_);
	hotkeysCheck_->setAction(bound.isEmpty() ? T("Live.Hotkeys.Action") : QString(), "quiet",
				 [this] { showSheet(Sheet::Hotkeys); });
	hotkeysCheck_->show();
}

void BluFoxDock::refreshStartOn()
{
	// Up to three of OBS's scenes: the Studio's usual first ones if they are
	// there, otherwise the first three.
	QStringList picks;
	const QString soon = obsctl::findScene(startingSoonNames());
	const QString chatting = obsctl::findScene(justChattingNames());
	if (!soon.isEmpty())
		picks << soon;
	for (const QString &n : sceneNames_) {
		if (picks.size() >= 3)
			break;
		if (!picks.contains(n) && n != chatting)
			picks << n;
	}
	if (!chatting.isEmpty() && !picks.contains(chatting)) {
		if (picks.size() >= 3)
			picks.removeLast();
		picks << chatting;
	}
	const bool show = picks.size() >= 2;
	startOnHead_->setVisible(show);
	startOn_->setVisible(show);
	if (!show)
		return;
	if (startOn_->property("names").toStringList() != picks) {
		startOn_->setProperty("names", picks);
		startOn_->setItems(picks, picks);
	}
	startOn_->setCurrent(Config::instance().startScene);
}

void BluFoxDock::refreshBar(const QVector<OutputStatus> &statuses)
{
	const Config &cfg = Config::instance();
	const MainStreamInfo main = OutputManager::instance().mainStream();
	int ready = 0;
	for (const OutputStatus &s : statuses) {
		if (s.isMain && !s.notSetUp && cfg.mainWithGoLive)
			++ready;
		if (!s.isMain) {
			const Destination *d = cfg.find(s.id);
			if (d && d->startWithObs && d->enabled && cfg.hasKey(d->id))
				++ready;
		}
	}
	const bool noPlatforms = cfg.destinations.isEmpty() && !main.streamConfigured;
	const bool before = phase_ == Phase::Before;
	const bool during = phase_ == Phase::During;
	const bool after = phase_ == Phase::After;

	// The button that was pressed goes away: keep the focus in the dock.
	if ((live_ && goLive_->hasFocus()) || (!live_ && end_->hasFocus()))
		setFocus(Qt::OtherFocusReason);
	goLive_->setVisible(before && ready > 0);
	const bool startsOn = before && ready > 0 && !cfg.startScene.isEmpty() && sceneNames_.contains(cfg.startScene);
	goLiveHint_->setText(startsOn ? T("Live.StartsOn").arg(cfg.startScene) : QString());
	goLiveHint_->setVisible(startsOn);
	addPlatform_->setVisible(before && noPlatforms);
	liveButtons_->setVisible(during);
	openChat_->setVisible(BluFoxApi::instance().isSignedIn());
	// Posting needs moments; once posted, the button says so.
	postHighlights_->setVisible(after && LiveService::instance().supports(LiveFeature::PostHighlights) &&
				    !recap_.moments().empty());
	postHighlights_->setEnabled(!highlightsPosting_ && !highlightsPosted_);
	postHighlights_->setText(highlightsPosted_ ? T("Recap.Posted") : T("Recap.PostHighlights"));
	fullRecap_->setVisible(after && BluFoxApi::instance().liveAvailable());
	newStream_->setVisible(after);
	bar_->setVisible(!goLive_->isHidden() || !addPlatform_->isHidden() || during || after ||
			 !feedback_->isHidden());
	if (before) {
		list_->setVisible(!noPlatforms);
		streamTo_->setVisible(!list_->isHidden());
		// Go live would do nothing: say so instead of showing a dead button.
		if (noPlatforms) {
			emptyTitle_->setText(T("Dock.Empty.Title"));
			emptyText_->setText(T("Dock.Empty.Text"));
			emptyCard_->show();
		} else if (ready == 0) {
			emptyTitle_->setText(T("Dock.NoneOn.Title"));
			emptyText_->setText(T("Dock.NoneOn.Text"));
			emptyCard_->show();
		} else {
			emptyCard_->hide();
		}
	}
	if (during) {
		QStringList names;
		for (const OutputStatus &s : statuses)
			if (s.state != OutputState::Off)
				names << (s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name);
		end_->setAccessibleDescription(names.isEmpty() ? QString() : T("Dock.End.Desc").arg(joinNames(names)));
	}
}

void BluFoxDock::refreshLiveScenes()
{
	// Four scenes as pictures (two columns), or every scene when wide.
	const int columns = 2;
	const int max = 4;
	const QStringList names = sceneNames_.mid(0, max);
	liveScenesHead_->setLink(sceneNames_.size() > max ? T("Live.AllScenes").arg(sceneNames_.size()) : QString());
	const bool show = names.size() >= 1;
	liveScenesHead_->setVisible(show);
	liveScenes_->setVisible(show);
	while (int(liveTiles_.size()) > names.size()) {
		liveTiles_.back()->deleteLater();
		liveTiles_.pop_back();
	}
	while (int(liveTiles_.size()) < names.size()) {
		auto *t = new SceneTile(liveScenes_);
		t->setColors(colors_);
		connect(t, &SceneTile::clicked, this, [this, t] { sceneClicked(t->scene(), false); });
		const int i = int(liveTiles_.size());
		liveScenesGrid_->addWidget(t, i / columns, i % columns);
		liveTiles_.push_back(t);
	}
	for (int i = 0; i < names.size(); ++i) {
		SceneTile *t = liveTiles_[size_t(i)];
		if (t->scene() != names[i])
			t->setImage(snapshots_.count(names[i]) ? snapshots_[names[i]] : QImage());
		t->setScene(names[i], i + 1);
		t->setState(names[i] == programScene_, !previewScene_.isEmpty() && names[i] == previewScene_);
	}
}

void BluFoxDock::refreshActions()
{
	if (phase_ != Phase::During)
		return;
	QuickRunner &runner = QuickRunner::instance();
	const QuickActionLayout &layout = runner.layout();
	// The first six that can work right now; the rest are hidden, not greyed out.
	std::vector<QuickAction> shown;
	for (const QuickAction a : layout.chosen)
		if (runner.canRun(a) && int(shown.size()) < kLiveQuickActions)
			shown.push_back(a);
	const int columns = qBound(2, layout.columns, 4);
	actionsHead_->setVisible(true);
	actionsGrid_->setVisible(!shown.empty());
	const bool rebuild = actionTiles_.size() != shown.size() ||
			     actionsGrid_->property("columns").toInt() != columns;
	if (rebuild) {
		for (ActionTile *t : actionTiles_)
			t->deleteLater();
		actionTiles_.clear();
		actionsGrid_->setProperty("columns", columns);
		for (size_t i = 0; i < shown.size(); ++i) {
			auto *t = new ActionTile(actionsGrid_);
			t->setColors(colors_);
			actionsLayout_->addWidget(t, int(i) / columns, int(i) % columns);
			actionTiles_.push_back(t);
		}
		for (int c = 0; c < 4; ++c)
			actionsLayout_->setColumnStretch(c, c < columns ? 1 : 0);
	}
	for (size_t i = 0; i < shown.size(); ++i) {
		ActionTile *t = actionTiles_[i];
		const QuickAction a = shown[i];
		const QuickActionInfo &info = quickActionInfo(a);
		t->set(QString::fromLatin1(info.icon), T(info.labelKey), runner.note(a), runner.hotkeyText(a));
		t->setActive(runner.isActive(a));
		t->setProperty("action", int(a));
		t->disconnect(this);
		connect(t, &ActionTile::clicked, this, [a] { QuickRunner::instance().run(a); });
	}
}

void BluFoxDock::showActionChoices(QuickAction a)
{
	// The choices only the streamer can make, next to the action's tile.
	LiveService &live = LiveService::instance();
	QMenu menu(this);
	menu.setStyleSheet(menuStyleSheet(colors_));
	if (a == QuickAction::Prediction && live.polls().prediction) {
		const PollState &p = *live.polls().prediction;
		QAction *head = menu.addAction(T("Actions.Prediction.Who").arg(p.title));
		head->setEnabled(false);
		for (const PollState::Choice &c : p.choices) {
			const QString id = c.id;
			QAction *act = menu.addAction(lineIconSet(QStringLiteral("trophy"), colors_.text2),
						      T("Actions.Prediction.Won").arg(c.title));
			connect(act, &QAction::triggered, this,
				[id] { LiveService::instance().resolvePrediction(id); });
		}
		menu.addSeparator();
		QAction *cancel =
			menu.addAction(lineIconSet(QStringLiteral("x"), colors_.text2), T("Actions.Prediction.Cancel"));
		connect(cancel, &QAction::triggered, this, [] { LiveService::instance().cancelPrediction(); });
	} else if (a == QuickAction::Giveaway && live.giveaway().running) {
		const GiveawayState &g = live.giveaway();
		QAction *head = menu.addAction(T("Actions.Giveaway.Joined").arg(g.prize).arg(g.entrants));
		head->setEnabled(false);
		const int count = g.winnersWanted;
		QAction *draw = menu.addAction(lineIconSet(QStringLiteral("gift"), colors_.text2),
					       count == 1 ? T("Actions.Giveaway.DrawOne")
							  : T("Actions.Giveaway.DrawMany").arg(count));
		draw->setEnabled(g.entrants > 0);
		connect(draw, &QAction::triggered, this, [count] { LiveService::instance().drawGiveaway(count); });
		QAction *end =
			menu.addAction(lineIconSet(QStringLiteral("stop"), colors_.text2), T("Actions.Giveaway.End"));
		connect(end, &QAction::triggered, this, [] { LiveService::instance().endGiveaway(); });
	} else {
		return;
	}
	// Under the tile when it is on screen, else under the header.
	QWidget *anchor = header_;
	for (ActionTile *t : actionTiles_)
		if (t->property("action").toInt() == int(a) && t->isVisible())
			anchor = t;
	if (!isVisible()) {
		flash(T("Actions.ChooseInDock"));
		return;
	}
	menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
}

void BluFoxDock::askRaidTarget()
{
	bool ok = false;
	const QString login = QInputDialog::getText(this, T("Actions.Raid.Title"), T("Actions.Raid.Ask"),
						    QLineEdit::Normal, QString(), &ok);
	if (!ok)
		return;
	const std::string clean = cleanTwitchLogin(login.toStdString());
	if (clean.empty()) {
		flash(T("Actions.Raid.BadLogin"));
		return;
	}
	LiveService::instance().raid(QString::fromStdString(clean));
}

void BluFoxDock::refreshHealth(const QVector<OutputStatus> &statuses)
{
	std::vector<HealthStrip::Item> items;
	for (const OutputStatus &s : statuses) {
		if (!running(s.state) && s.state != OutputState::Starting)
			continue;
		const QString key = s.isMain ? QStringLiteral("__main__") : s.id;
		const auto it = sentKbps_.find(key);
		OutputHealthInput in;
		in.kbps = it == sentKbps_.end() ? -1 : it->second;
		in.wantedKbps = s.video.bitrateKbps;
		in.droppedRecent = s.drops.cause == DropCause::Network ? qMax(1, s.droppedFrames) : 0;
		in.totalRecent = s.totalFrames;
		in.congestion = s.congestion;
		in.reconnecting = s.state == OutputState::Reconnecting;
		HealthStrip::Item item;
		item.label = s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name;
		item.tone = outputHealth(in);
		if (s.state == OutputState::Reconnecting)
			item.value = T("State.Reconnecting");
		else if (s.droppedFrames > 0)
			item.value = T("Health.Dropped").arg(formatNumber(s.droppedFrames));
		else if (in.kbps >= 0)
			item.value = QString::fromStdString(formatBitrate(in.kbps));
		else
			item.value = stateText(s.state);
		items.push_back(item);
	}
	if (cpu_ >= 0.0) {
		HealthStrip::Item cpu;
		cpu.label = T("Health.Cpu");
		cpu.value = T("Health.Percent").arg(qRound(cpu_));
		cpu.tone = cpuHealth(cpu_);
		items.push_back(cpu);
	}
	health_->setItems(items);
	health_->setVisible(!items.empty());
}

void BluFoxDock::refreshEvent()
{
	if (phase_ != Phase::During)
		return;
	// The latest events: one in the standard column, five in the wide one.
	const QueueView &q = LiveService::instance().queue();
	std::vector<QueueEntry> list = eventList(q, EventFilter::All);
	const size_t max = size_ == Size::Wide ? 5 : 1;
	if (list.size() > max)
		list.resize(max);
	// Without the alert queue: the last raid BluFox knows of, while it belongs to this stream.
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	const qint64 since = OutputManager::instance().liveSinceMs();
	const bool raidOnly = list.empty() && api.isSignedIn() && s.valid && s.lastRaid.has_value() &&
			      (since <= 0 || !s.lastRaid->at.isValid() || s.lastRaid->at.toMSecsSinceEpoch() >= since);
	const size_t n = raidOnly ? 1 : list.size();
	while (eventRows_.size() > n) {
		eventRows_.back()->deleteLater();
		eventRows_.pop_back();
	}
	while (eventRows_.size() < n) {
		auto *r = new EventRow(eventBox_);
		r->setColors(colors_);
		eventLayout_->addWidget(r);
		eventRows_.push_back(r);
	}
	if (raidOnly) {
		const RaidInfo &raid = *s.lastRaid;
		const QString viewers = formatNumber(raid.viewers);
		eventRows_[0]->set(QStringLiteral("users"), QColor(0xff, 0x8a, 0x63), Platform::Twitch, true,
				   raid.from.isEmpty() ? T("Event.RaidAnon") : T("Event.Raided").arg(raid.from),
				   T("Event.Viewers").arg(viewers),
				   raid.at.isValid() ? agoText(raid.at.toMSecsSinceEpoch()) : QString());
	} else {
		for (size_t i = 0; i < n; ++i) {
			const QueueEntry &e = list[i];
			QColor tint;
			const QString icon = eventIcon(e, &tint);
			const Platform p = e.platform == AlertPlatform::YouTube ? Platform::YouTube : Platform::Twitch;
			eventRows_[i]->set(icon, tint, p,
					   e.platform == AlertPlatform::Twitch || e.platform == AlertPlatform::YouTube,
					   eventTitle(e), eventDetail(e),
					   agoText(e.startedAt > 0 ? e.startedAt : e.enqueuedAt));
		}
	}
	eventBox_->setVisible(n > 0);
}

void BluFoxDock::refreshAfter()
{
	const QDateTime ended = QDateTime::fromMSecsSinceEpoch(
		recap_.endedAt() > 0 ? recap_.endedAt() : QDateTime::currentMSecsSinceEpoch());
	const qint64 m = recap_.seconds() / 60;
	const QString length = m >= 60 ? T("Live.HoursMinutes").arg(m / 60).arg(m % 60) : T("Live.Minutes").arg(m);
	afterSub_->setText(
		T("Recap.Ended")
			.arg(QLocale(QString::fromUtf8(obs_get_locale())).toString(ended.time(), QLocale::ShortFormat),
			     length));
	// BluFox's statistics for this stream when it has them (the same numbers
	// as the website), otherwise what the dock counted from the alerts.
	const ServerRecap &server = LiveService::instance().recap();
	const bool fromServer = recapMatches(server, recap_.startedAt());
	const int peak = fromServer && server.peakViewers >= 0 ? server.peakViewers : recap_.peakViewers();
	// The change against the stream before this one (saved when it ended).
	const QString change = QString::fromStdString(percentChange(peak, previousPeak_));
	statPeak_->set(peak >= 0 ? formatNumber(peak) : QStringLiteral("\u2014"), T("Recap.Peak"), change);
	if (fromServer) {
		statFollows_->set(formatNumber(server.follows), T("Recap.Follows"));
		statSubs_->set(formatNumber(server.subs), T("Recap.Subs"));
		// BluFox doesn't keep tips per stream yet (null): no tile rather than a 0.
		if (server.tipsKnown)
			statTips_->set(server.tipsAmount.isEmpty() ? formatNumber(server.tipsCount) : server.tipsAmount,
				       T("Recap.TipsAndBits"),
				       server.bits > 0 ? T("Recap.Bits").arg(formatNumber(server.bits)) : QString());
		statFollows_->setVisible(true);
		statSubs_->setVisible(true);
		statTips_->setVisible(server.tipsKnown);
		afterNote_->setText(T("Recap.FromBluFox"));
		afterNote_->setVisible(true);
	} else {
		statFollows_->set(formatNumber(recap_.follows()), T("Recap.Follows"));
		statSubs_->set(formatNumber(recap_.subs()), T("Recap.Subs"));
		statTips_->set(formatNumber(recap_.tips()), T("Recap.Tips"),
			       recap_.bits() > 0 ? T("Recap.Bits").arg(formatNumber(recap_.bits())) : QString());
		const bool counted = LiveService::instance().supports(LiveFeature::AlertQueue);
		statFollows_->setVisible(counted);
		statSubs_->setVisible(counted);
		statTips_->setVisible(counted);
		afterNote_->setText(T("Recap.Counted"));
		afterNote_->setVisible(counted);
	}

	clearLayout(momentsLayout_);
	const auto &moments = recap_.moments();
	for (const StreamRecap::Moment &mo : moments) {
		auto *row = new QFrame(after_);
		row->setObjectName(QStringLiteral("momentRow"));
		auto *rl = new QHBoxLayout(row);
		rl->setContentsMargins(10, 8, 10, 8);
		rl->setSpacing(10);
		auto *icon = new QLabel(row);
		icon->setFixedSize(30, 30);
		const bool raid = mo.kind == "raid";
		const bool clip = mo.kind == "clip";
		QPixmap pm(QSize(30, 30) * devicePixelRatioF());
		pm.setDevicePixelRatio(devicePixelRatioF());
		pm.fill(Qt::transparent);
		{
			QPainter p(&pm);
			p.setRenderHint(QPainter::Antialiasing);
			QColor tint = raid ? QColor(0xff, 0x8a, 0x63) : colors_.emberText;
			QColor bg = tint;
			bg.setAlphaF(0.14f);
			p.setPen(Qt::NoPen);
			p.setBrush(bg);
			p.drawRoundedRect(QRectF(0, 0, 30, 30), 9, 9);
			p.drawPixmap(QPointF(8, 8),
				     lineIcon(raid ? QStringLiteral("users")
						   : (clip ? QStringLiteral("scissors") : QStringLiteral("bookmark")),
					      tint, 14, devicePixelRatioF()));
		}
		icon->setPixmap(pm);
		rl->addWidget(icon);
		auto *text = new QVBoxLayout();
		text->setSpacing(0);
		const QString title = raid ? T("Recap.RaidFrom").arg(QString::fromStdString(mo.title))
					   : QString::fromStdString(mo.title);
		QStringList detail;
		if (raid && !mo.detail.empty())
			detail << T("Event.Viewers").arg(formatNumber(QString::fromStdString(mo.detail).toInt()));
		detail << QString::fromStdString(formatDuration(mo.positionSeconds));
		text->addWidget(makeLabel(title, "eventTitle", row));
		text->addWidget(makeLabel(detail.join(QStringLiteral(" \u00b7 ")), "eventDetail", row));
		rl->addLayout(text, 1);
		momentsLayout_->addWidget(row);
	}
	momentsEmpty_->setVisible(moments.empty());
	momentsHead_->link()->setVisible(BluFoxApi::instance().liveAvailable());
}

void BluFoxDock::placeRows()
{
	// The platform rows: in "Stream to" before the stream, in Stream health while live.
	QVBoxLayout *target = live_ ? healthPlatforms_ : beforeRowsHost_;
	if (target->indexOf(list_) < 0) {
		list_->setParent(nullptr);
		target->addWidget(list_);
		list_->show();
	}
}

void BluFoxDock::placeWideParts()
{
	// Wide: health and the latest events move to the right column, with the chat.
	const bool wide = size_ == Size::Wide && phase_ == Phase::During;
	rightCol_->setVisible(wide);
	if (wide) {
		if (rightLayout_->indexOf(eventBox_) < 0) {
			rightLayout_->insertWidget(1, eventBox_);
			rightLayout_->insertWidget(2, health_);
			if (rightLayout_->indexOf(wideChat_) < 0) {
				rightLayout_->insertWidget(3, wideChatHead_);
				rightLayout_->insertWidget(4, wideChat_, 1);
			}
		}
	} else if (duringLayout_->indexOf(eventBox_) < 0) {
		duringLayout_->addWidget(health_);
		duringLayout_->addWidget(eventBox_);
	}
	wideChat_->setVisible(wide && BluFoxApi::instance().isSignedIn());
	wideChatHead_->setVisible(wide && BluFoxApi::instance().isSignedIn());
	updateChatPolling();
}

void BluFoxDock::refreshWide()
{
	if (size_ != Size::Wide)
		return;
	placeWideParts();
	wideActivityHead_->setVisible(phase_ == Phase::During && !eventRows_.empty());
}

// --- ported from dock 2: notice, platform rows ------------------------------

void BluFoxDock::refreshNotice(const QVector<OutputStatus> &statuses)
{
	const bool live = live_;
	struct Action {
		QString label;
		const char *kind = "secondary";
		const char *tone = "";
		QString icon;
		std::function<void()> run;
	};
	struct Spec {
		QString kind;
		QString title;
		QString text;
		QString tip; // more for the tooltip and screen readers
		std::vector<Action> actions;
		int progress = -1;   // a bar under the text
		bool reopen = false; // "Open OBS again" check box
	} spec;
	const Config &cfg = Config::instance();

	// Twitch rules: checked before Go live. Shown while another output would
	// be sharper than Twitch, and hidden after "Not now" until that changes.
	std::vector<NamedQuality> qualities;
	std::vector<OutputLoad> loads;
	std::vector<QString> loadIds;
	std::vector<Issue> issues;
	int activeCount = 0;
	for (const OutputStatus &s : statuses) {
		if (s.isMain ? (s.notSetUp || (!cfg.mainWithGoLive && !running(s.state))) : !s.enabled)
			continue;
		const Destination *d = s.isMain ? nullptr : cfg.find(s.id);
		if (!s.isMain && (!d || !d->startWithObs) && !running(s.state))
			continue;
		qualities.push_back({s.isMain ? std::string() : s.id.toStdString(), s.platform, s.video});
		OutputLoad l;
		l.name = s.name.toStdString();
		l.platform = s.platform;
		l.videoKbps = s.video.bitrateKbps;
		l.audioKbps = s.audioKbps;
		l.isMain = s.isMain;
		l.height = s.video.height;
		l.running = running(s.state);
		loads.push_back(l);
		loadIds.push_back(s.id);
		if (running(s.state))
			++activeCount;
		if (running(s.state) && s.congestion > 0.6f)
			issues.push_back({IssueKind::UploadTooLow, std::string()});
	}
	// A clean upload test is a lower bound: above it nothing is known, so
	// there is no warning (only congestion while live, above).
	const UploadAssessment upload =
		assessUpload(loads, cfg.uploadKbps, cfg.uploadAtLeast ? UploadBound::AtLeast : UploadBound::Measured);
	if (upload.verdict == UploadVerdict::TooLow)
		issues.push_back({IssueKind::UploadTooLow, std::string()});
	twitchNoteKey_.clear();
	QString twitchKey;
	if (!live) {
		const auto violations = twitchFirstViolations(qualities);
		if (!violations.empty()) {
			QStringList parts;
			for (const NamedQuality &q : qualities)
				parts << QStringLiteral("%1:%2/%3/%4")
						 .arg(QString::fromStdString(q.name))
						 .arg(q.video.height)
						 .arg(q.video.fps)
						 .arg(q.video.bitrateKbps);
			twitchKey = parts.join(QLatin1Char(','));
			if (twitchKey != cfg.twitchNoteDismissed)
				for (const std::string &id : violations)
					issues.push_back({IssueKind::TwitchNotBest, id});
		}
	}
	// OBS's own stream to Twitch above Twitch's guidelines (e.g. 1440p60).
	// "Not now" hides it for that height and frame rate until OBS's video
	// settings change or OBS restarts.
	VideoSettings aboveVideo;
	if (!live) {
		for (const NamedQuality &q : qualities) {
			if (!q.name.empty() || q.platform != Platform::Twitch)
				continue;
			const bool hidden = aboveDismissed_.hides(q.video);
			if (twitchMainAboveGuidelines(q.video,
						      OutputManager::instance().mainStream().enhancedBroadcasting)) {
				aboveVideo = q.video;
				if (!hidden)
					issues.push_back({IssueKind::TwitchAboveGuidelines, std::string()});
			}
			break;
		}
	}
	if (tokenRejected_ && !BluFoxApi::instance().isSignedIn())
		issues.push_back({IssueKind::BluFoxSignedOut, std::string()});

	Updater &up = Updater::instance();
	const UpdateCheck &uc = UpdateCheck::instance();
	const QString version = UpdateCheck::displayVersion(uc.latestTag());
	const QString upVersion = UpdateCheck::displayVersion(up.tag());
	const UpdateBlock block = up.block();
	const QString blockText = block == UpdateBlock::Recording ? T("Update.Blocked.Recording")
								  : T("Update.Blocked.Streaming");
	bool decided = false;
	switch (up.state()) {
	case Updater::State::Fetching:
	case Updater::State::Downloading:
		spec.kind = QStringLiteral("info");
		spec.title = T("Update.Downloading").arg(upVersion);
		spec.progress = up.progress();
		spec.actions.push_back({T("Common.Cancel"), "quiet", "text", QString(), [] {
						Updater::instance().cancel();
					}});
		decided = true;
		break;
	case Updater::State::Waiting:
		spec.kind = QStringLiteral("info");
		spec.title = T("Update.Waiting.Title");
		spec.text = T("Update.Waiting.Text");
		decided = true;
		break;
	case Updater::State::Ready:
		spec.kind = QStringLiteral("info");
		spec.title = T("Update.Ready.Title").arg(upVersion);
		if (block != UpdateBlock::None) {
			// Never while streaming or recording: say why, offer nothing.
			spec.text = blockText;
		} else {
			spec.text = up.errorKey().isEmpty()
					    ? T("Update.Ready.Text")
					    : T(up.errorKey()) + QLatin1Char(' ') + T("Update.Ready.Text");
			spec.reopen = true;
			spec.actions.push_back({T("Update.Restart"), "secondary", "", QString(), [] {
							Updater::instance().installAndRestart(
								Config::instance().reopenObsAfterUpdate);
						}});
		}
		decided = true;
		break;
	case Updater::State::Failed:
		if (live)
			break;
		spec.kind = QStringLiteral("warn");
		spec.title = T("Update.Failed.Title");
		spec.text = T(up.errorKey());
		spec.actions.push_back({T("Update.TryAgain"), "secondary", "", QString(), [] {
						Updater &u = Updater::instance();
						const QString latest = UpdateCheck::instance().latestTag();
						u.start(latest.isEmpty() ? u.tag() : latest);
					}});
		if (!uc.releaseUrl().isEmpty())
			spec.actions.push_back(
				{T("Update.ViewOnGitHub"), "quiet", "text", QString(), [url = uc.releaseUrl()] {
					 openHttpsLink(url);
				 }});
		decided = true;
		break;
	case Updater::State::Idle:
		break;
	}
	if (!decided && !live && uc.hasUpdate() && !updateNoteHidden_)
		issues.push_back({IssueKind::UpdateAvailable, std::string()});

	auto notNow = [this](std::function<void()> onClick) {
		return Action{T("Common.NotNow"), "quiet", "", QString(), std::move(onClick)};
	};
	const std::optional<Issue> pick = decided ? std::nullopt : pickBanner(issues);
	if (pick) {
		switch (pick->kind) {
		case IssueKind::TwitchNotBest: {
			const int t = bestTwitchIndex(qualities);
			if (t < 0)
				break;
			twitchNoteKey_ = twitchKey;
			const VideoSettings twitch = qualities[static_cast<size_t>(t)].video;
			const QString id = QString::fromStdString(pick->subject);
			const QString q = qualityText(twitch);
			spec.kind = QStringLiteral("warn");
			spec.title = T("Twitch.Note.Title");
			if (id.isEmpty()) {
				// OBS's own stream is sharper. The plugin never changes OBS's
				// settings: it says what to do and opens OBS's Settings.
				spec.text = T("Twitch.Note.Main").arg(q);
				spec.actions.push_back({T("Main.OpenSettings"), "secondary", "", QString(), [] {
								openObsSettings();
							}});
			} else {
				const QString name = OutputManager::instance().outputName(id);
				spec.text = T("Twitch.Note.Other").arg(name, q);
				spec.actions.push_back({T("Twitch.Note.Match").arg(name).arg(twitch.height),
							"secondary", "", QString(), [this, id, twitch] {
								matchTwitch(id, twitch);
							}});
			}
			spec.actions.push_back(notNow([this, twitchKey] {
				Config::instance().twitchNoteDismissed = twitchKey;
				Config::instance().save();
				QTimer::singleShot(0, this, &BluFoxDock::refresh);
			}));
			break;
		}
		case IssueKind::TwitchAboveGuidelines: {
			// The plugin never changes OBS's settings: it says what to do and
			// opens OBS's Settings.
			spec.kind = QStringLiteral("warn");
			spec.title = T("Twitch.Above.Title").arg(qualityText(aboveVideo));
			spec.text = T("Twitch.Above.Text");
			spec.tip = T("Twitch.Above.Tip");
			spec.actions.push_back({T("Main.OpenSettings"), "secondary", "", QString(), [] {
							openObsSettings();
						}});
			spec.actions.push_back(notNow([this, aboveVideo] {
				aboveDismissed_.dismiss(aboveVideo);
				QTimer::singleShot(0, this, &BluFoxDock::refresh);
			}));
			break;
		}
		case IssueKind::UploadTooLow: {
			const int n = qMax(activeCount, static_cast<int>(loads.size()));
			spec.kind = QStringLiteral("warn");
			spec.title = T("Upload.Low.Title").arg(n);
			spec.text = T("Upload.Low.Text");
			if (upload.suggestLowerIndex >= 0) {
				const QString lowerId = loadIds[static_cast<size_t>(upload.suggestLowerIndex)];
				const Destination *ld = cfg.find(lowerId);
				const QString lowerName = ld ? ld->displayName() : QString();
				const int h = upload.suggestHeight;
				const int kbps = upload.suggestBitrateKbps;
				spec.actions.push_back({T("Upload.Low.Action").arg(lowerName).arg(h), "secondary", "",
							QString(), [lowerId, h, kbps] {
								Destination *dest = Config::instance().find(lowerId);
								if (!dest)
									return;
								dest->height = h;
								dest->bitrateKbps = kbps;
								dest->encoderMode = EncoderMode::Own;
								Config::instance().save();
								// Restarts only that output; the others keep going.
								OutputManager::instance().restart(lowerId);
							}});
			}
			break;
		}
		case IssueKind::BluFoxSignedOut:
			spec.kind = QStringLiteral("info");
			spec.title = T("SignedOut.Title");
			spec.text = T("SignedOut.Text");
			spec.actions.push_back({T("SignedOut.Action"), "secondary", "", QString(), [this] {
							signIn();
						}});
			break;
		case IssueKind::UpdateAvailable:
			spec.kind = QStringLiteral("info");
			spec.title = T("Update.Available.Title").arg(version);
			spec.text = T("Update.Available.Text").arg(UpdateCheck::currentVersion());
			if (!Updater::supported())
				spec.actions.push_back({T("Update.ViewOnGitHub"), "secondary", "",
							QStringLiteral("ext"), [url = uc.releaseUrl()] {
								openHttpsLink(url);
							}});
			else if (block == UpdateBlock::None)
				spec.actions.push_back({T("Menu.Update").arg(version), "secondary", "",
							QStringLiteral("download"), [tag = uc.latestTag()] {
								Updater::instance().start(tag);
							}});
			else
				spec.text = blockText;
			spec.actions.push_back(notNow([this] {
				updateNoteHidden_ = true;
				QTimer::singleShot(0, this, &BluFoxDock::refresh);
			}));
			break;
		case IssueKind::OutputError:
		case IssueKind::KeepsReconnecting:
		case IssueKind::CombinedChatInScene:
			// Problems with one platform stay in its row.
			break;
		}
	}

	// Overlay changes from BluFox reach OBS by themselves: said once.
	if (spec.kind.isEmpty() && SceneSync::instance().overlaysNotice() && BluFoxApi::instance().liveAvailable()) {
		spec.kind = QStringLiteral("info");
		spec.title = T("Scenes.Updated.Title");
		spec.text = T("Scenes.Updated.Text");
		spec.actions.push_back({T("Scenes.Updated.GotIt"), "quiet", "text", QString(), [] {
						SceneSync::instance().acknowledgeOverlays();
					}});
	}
	if (spec.kind.isEmpty()) {
		noticeKey_.clear();
		notice_->hide();
		return;
	}
	QStringList keyParts{spec.kind,
			     spec.title,
			     spec.text,
			     spec.tip,
			     spec.reopen ? QStringLiteral("r") : QString(),
			     spec.progress >= 0 ? QStringLiteral("p") : QString()};
	for (const Action &a : spec.actions)
		keyParts << a.label;
	const QString key = keyParts.join(QChar(0x1f));
	if (key == noticeKey_ && notice_->isVisible()) {
		// Same notice: only the bar moves, nothing is rebuilt (focus stays).
		if (noticeBar_ && spec.progress >= 0)
			noticeBar_->setValue(spec.progress);
		return;
	}
	noticeKey_ = key;
	notice_->clearActions();
	clearLayout(notice_->extra()->layout());
	noticeBar_ = nullptr;
	notice_->set(spec.kind.toLatin1().constData(), spec.title, spec.text, colors_);
	notice_->setToolTip(spec.tip);
	if (!spec.tip.isEmpty())
		notice_->setAccessibleDescription(spec.text + QLatin1Char(' ') + spec.tip);
	notice_->extra()->setVisible(spec.progress >= 0 || spec.reopen);
	if (spec.progress >= 0) {
		noticeBar_ = new QProgressBar(notice_->extra());
		noticeBar_->setObjectName(QStringLiteral("meter"));
		noticeBar_->setTextVisible(false);
		noticeBar_->setRange(0, 100);
		noticeBar_->setValue(spec.progress);
		noticeBar_->setAccessibleName(spec.title);
		notice_->extra()->layout()->addWidget(noticeBar_);
	}
	if (spec.reopen) {
		auto *reopen = new QCheckBox(T("Update.Reopen"), notice_->extra());
		reopen->setChecked(cfg.reopenObsAfterUpdate);
		reopen->setFocusPolicy(Qt::StrongFocus);
		connect(reopen, &QCheckBox::toggled, this, [](bool on) {
			Config::instance().reopenObsAfterUpdate = on;
			Config::instance().save();
		});
		notice_->extra()->layout()->addWidget(reopen);
	}
	for (const Action &a : spec.actions) {
		auto *b = makeButton(a.label, a.kind, 36, notice_);
		if (a.tone[0] != '\0')
			setTone(b, a.tone);
		if (!a.icon.isEmpty())
			b->setIcon(lineIconSet(a.icon, colors_.text));
		auto run = a.run;
		connect(b, &QPushButton::clicked, this, [run] {
			// A copy: the action usually refreshes the dock, which rebuilds
			// this notice while the click is still running.
			const std::function<void()> fn = run;
			if (fn)
				fn();
		});
		notice_->actions()->addWidget(b);
	}
	notice_->actions()->addStretch(1);
	notice_->show();
}

void BluFoxDock::refreshRows(const QVector<OutputStatus> &statuses)
{
	const bool live = live_;
	const Config &cfg = Config::instance();
	std::map<QString, bool> seen;
	int index = 0;
	PlatformRow *lastRow = nullptr;
	const bool twitchNote = !twitchNoteKey_.isEmpty();
	for (const OutputStatus &s : statuses) {
		const QString key = s.isMain ? QStringLiteral("__main__") : s.id;
		Row &r = rowFor(key);
		seen[key] = true;
		if (rowsLayout_->indexOf(r.row) != index) {
			rowsLayout_->removeWidget(r.row);
			rowsLayout_->insertWidget(index, r.row);
		}
		++index;
		lastRow = r.row;
		r.row->setLast(false);

		QString name = s.name;
		if (s.isMain && s.platform == Platform::Custom)
			name = T("Main.Name");
		r.row->setPlatform(s.platform, name);

		const Destination *d = s.isMain ? nullptr : cfg.find(s.id);
		const bool included = s.isMain ? cfg.mainWithGoLive : (d && d->startWithObs && d->enabled);

		QString sub;
		const char *tone = "";
		bool spin = false;
		bool showToggle = false, showFix = false, on = included;

		if (!live) {
			if (s.isMain && s.notSetUp) {
				sub = T("Dock.MainNotSetUp");
				tone = "warn";
				showFix = true;
			} else if (!s.isMain && d && !Config::instance().hasKey(d->id)) {
				sub = T("Dock.NoKey");
				tone = "bad";
				showFix = true;
			} else if (s.state == OutputState::Error) {
				sub = s.lastError.isEmpty() ? T("State.Error") : s.lastError;
				tone = "bad";
				showFix = true;
			} else {
				showToggle = true;
				// "OBS stream" under the platform OBS streams to; a custom
				// server is already called "OBS stream", so no second line.
				if (s.isMain && s.platform != Platform::Custom)
					sub = T("Dock.ObsStream");
				else if (!included)
					sub = T("State.Off");
				const QString need = s.isMain ? QString() : mainNeedText(s.mainNeed);
				if (included && !need.isEmpty()) {
					sub = need;
					tone = "warn";
				}
				// The Twitch note names the qualities right in the rows.
				if (twitchNote && included && s.video.height > 0 &&
				    (s.isMain || s.platform == Platform::Twitch)) {
					const QString q = qualityText(s.video);
					sub = s.isMain ? T("Dock.ObsStreamQuality").arg(q) : q;
				}
			}
		} else {
			// While live: each platform's health in its line, and its switch.
			switch (s.state) {
			case OutputState::Live: {
				QStringList parts{T("State.Live")};
				if (s.video.bitrateKbps > 0)
					parts << T("Dock.Health.Kbps").arg(formatNumber(s.video.bitrateKbps));
				else if (s.video.height > 0)
					parts << qualityText(s.video);
				// "0 dropped" only where there is room; a loss always shows.
				if (s.droppedFrames > 0 || size_ != Size::Standard || width() >= 360)
					parts << T("Dock.Health.Dropped").arg(formatNumber(s.droppedFrames));
				sub = parts.join(QStringLiteral(" · "));
				tone = s.drops.cause != DropCause::None ? "warn" : "ok";
				showToggle = true;
				on = true;
				break;
			}
			case OutputState::Starting:
			case OutputState::Stopping:
				sub = stateText(s.state);
				tone = "warn";
				spin = true;
				showToggle = true;
				on = s.state == OutputState::Starting;
				break;
			case OutputState::Reconnecting:
				sub = T("State.Reconnecting");
				tone = "warn";
				spin = true;
				showToggle = true;
				on = true;
				break;
			case OutputState::Error:
				sub = s.lastError.isEmpty() ? T("State.Error") : s.lastError;
				tone = "bad";
				showFix = true;
				break;
			case OutputState::Off:
				// Not part of this stream: it can still join.
				sub = T("State.Off");
				showToggle = s.isMain ? !s.notSetUp : (d && Config::instance().hasKey(d->id));
				on = false;
				break;
			}
		}
		r.row->setSub(sub, tone, spin, colors_.warn);
		r.toggle->setVisible(showToggle);
		r.fix->setVisible(showFix);
		if (showToggle) {
			const QSignalBlocker block(r.toggle);
			r.toggle->setChecked(on);
			if (live) {
				r.toggle->setAccessibleName(T("Dock.LiveSwitch").arg(name));
				r.toggle->setToolTip(s.isMain ? T("Dock.LiveSwitch.Main")
							      : T("Dock.LiveSwitch.Tip").arg(name));
			} else {
				r.toggle->setAccessibleName(T("Dock.Include").arg(name));
				r.toggle->setToolTip(T("Dock.Include.Tip").arg(name));
			}
		}
		describe(r.fix, T("Dock.Fix"), s.isMain ? T("Dock.Fix.Main") : T("Dock.Fix.Tip").arg(name));
		r.row->setAccessibleName(QStringList({name, sub}).join(QStringLiteral(". ")).trimmed());
	}
	for (auto it = rows_.begin(); it != rows_.end();) {
		if (!seen.count(it->first)) {
			it->second.row->hide();
			it->second.row->deleteLater();
			it = rows_.erase(it);
		} else {
			++it;
		}
	}
	if (lastRow)
		lastRow->setLast(true);
	list_->setVisible(!rows_.empty());
}

BluFoxDock::Row &BluFoxDock::rowFor(const QString &key)
{
	auto it = rows_.find(key);
	if (it != rows_.end())
		return it->second;
	Row r;
	r.row = new PlatformRow(58, list_);
	// A health line or a problem in a narrow dock: two lines, never cut off.
	r.row->setSubWraps(true);
	r.toggle = new Switch(r.row);
	r.toggle->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			    colors_.focus);
	r.fix = makeButton(T("Dock.Fix"), "secondary", 34, r.row);
	r.row->right()->addWidget(r.fix);
	r.row->right()->addWidget(r.toggle);
	const QString id = key == QLatin1String("__main__") ? QString() : key;
	connect(r.toggle, &Switch::clicked, this, [this, id](bool on) {
		if (live_) {
			// While live a switch is that platform's stream right now. OBS's
			// own stream carries the others, so switching it off asks first,
			// like End stream.
			if (id.isEmpty()) {
				if (on)
					obs_frontend_streaming_start();
				else
					askEndStream();
			} else if (on) {
				OutputManager::instance().start(id);
			} else {
				OutputManager::instance().stop(id);
			}
			QTimer::singleShot(0, this, &BluFoxDock::refresh);
			return;
		}
		Config &cfg = Config::instance();
		if (id.isEmpty()) {
			cfg.mainWithGoLive = on;
		} else if (Destination *d = cfg.find(id)) {
			d->startWithObs = on;
			if (on)
				d->enabled = true;
		}
		cfg.save();
		QTimer::singleShot(0, this, &BluFoxDock::refresh);
	});
	connect(r.fix, &QPushButton::clicked, this, [this, id] {
		if (id.isEmpty())
			openObsSettings();
		else
			openSettings(id);
	});
	return rows_.emplace(key, r).first->second;
}

void BluFoxDock::matchTwitch(QString id, VideoSettings twitch)
{
	OutputManager &om = OutputManager::instance();
	Destination *dest = Config::instance().find(id);
	if (!dest || twitch.height <= 0)
		return;
	const MainStreamInfo main = om.mainStream();
	MainEncoderInfo mainEncoder = main.encoder;
	if (!mainEncoder.available && main.probed && main.streamConfigured) {
		mainEncoder.available = true;
		mainEncoder.video = main.configured;
	}
	int baseW = 0;
	int baseH = 0;
	om.baseSize(*dest, &baseW, &baseH);
	const TwitchMatch m = matchDestinationToTwitch(dest->platform, om.wantedSettings(*dest).codec, twitch,
						       mainEncoder, baseW, baseH);
	dest->height = m.height;
	dest->bitrateKbps = m.bitrateKbps;
	dest->encoderMode = m.mode;
	Config::instance().save();
	om.restart(id);
}

} // namespace blufox
