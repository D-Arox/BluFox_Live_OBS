// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock.hpp"
#include "i18n.hpp"
#include "scene_builder.hpp"
#include "scene_thumb.hpp"
#include "settings_dialog.hpp"
#include "widgets.hpp"
#include "wizard.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/update_check.hpp"
#include "../net/updater.hpp"
#include "../scenes/scene_sync.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.h>

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLocale>
#include <QPropertyAnimation>
#include <QResizeEvent>

namespace blufox {

namespace {

constexpr int kWideFrom = 760;
constexpr int kStreamColumn = 360;
constexpr const char *kHelpUrl = "https://github.com/D-Arox/BluFox_Live_OBS#readme";

bool running(OutputState s)
{
	return s == OutputState::Live || s == OutputState::Reconnecting;
}

bool active(OutputState s)
{
	return s != OutputState::Off && s != OutputState::Error;
}

QString qualityText(const VideoSettings &v)
{
	if (v.height <= 0)
		return QString();
	return QStringLiteral("%1p%2").arg(v.height).arg(v.fps > 0 ? QString::number(v.fps) : QString());
}

QString joinNames(const QStringList &names)
{
	if (names.size() <= 1)
		return names.join(QString());
	return T("Common.ListAnd").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.last());
}

QWidget *detailRow(const QString &key, QLabel **value, QWidget *parent)
{
	auto *w = new QWidget(parent);
	auto *row = new QHBoxLayout(w);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(10);
	row->addWidget(makeLabel(key, "detailKey", w));
	row->addStretch(1);
	*value = makeLabel(QString(), "detailValue", w);
	(*value)->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	row->addWidget(*value);
	return w;
}

} // namespace

// ---------------------------------------------------------------------------

BluFoxDock::BluFoxDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAccessibleName(T("Dock.Title"));
	setAttribute(Qt::WA_StyledBackground, true);
	setFocusPolicy(Qt::ClickFocus);
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	// Stream / Chat
	tabs_ = new QFrame(this);
	tabs_->setObjectName(QStringLiteral("tabs"));
	auto *tabRow = new QHBoxLayout(tabs_);
	tabRow->setContentsMargins(0, 0, 0, 0);
	tabRow->setSpacing(0);
	streamTabButton_ = new QPushButton(T("Dock.Tab.Stream"), tabs_);
	chatTabButton_ = new QPushButton(T("Dock.Tab.Chat"), tabs_);
	for (QPushButton *b : {streamTabButton_, chatTabButton_}) {
		b->setObjectName(QStringLiteral("tab"));
		b->setCheckable(true);
		b->setAutoExclusive(true);
		b->setFocusPolicy(Qt::StrongFocus);
		keyboardFocusRing(b);
		b->setCursor(Qt::PointingHandCursor);
		b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		b->setMinimumHeight(40);
	}
	streamTabButton_->setChecked(true);
	// The new-message count sits inside the Chat tab, right of its word.
	badge_ = makeLabel(QString(), "badge", chatTabButton_);
	badge_->setAlignment(Qt::AlignCenter);
	badge_->hide();
	tabRow->addWidget(streamTabButton_, 1);
	tabRow->addWidget(chatTabButton_, 1);
	outer->addWidget(tabs_);
	connect(streamTabButton_, &QPushButton::clicked, this, [this] { setTab(false); });
	connect(chatTabButton_, &QPushButton::clicked, this, [this] { setTab(true); });

	body_ = new QWidget(this);
	auto *bodyRow = new QHBoxLayout(body_);
	bodyRow->setContentsMargins(0, 0, 0, 0);
	bodyRow->setSpacing(0);
	streamColumn_ = new QFrame(body_);
	auto *col = new QVBoxLayout(streamColumn_);
	col->setContentsMargins(0, 0, 0, 0);
	streamPage_ = buildStreamPage();
	col->addWidget(streamPage_);
	chat_ = new ChatPanel(ChatPanel::Mode::Tab, body_);
	chat_->hide();
	bodyRow->addWidget(streamColumn_, 1);
	bodyRow->addWidget(chat_, 1);
	outer->addWidget(body_, 1);
	connect(chat_, &ChatPanel::connectRequested, this, &BluFoxDock::signIn);
	connect(chat_, &ChatPanel::unreadChanged, this, [this](int n) {
		badge_->setText(n >= 100 ? QStringLiteral("99+")
					 : (n >= 10 ? QStringLiteral("9+") : QString::number(n)));
		badge_->setVisible(n > 0 && !chatTab_ && !wide_);
		chatTabButton_->setAccessibleName(n > 0 ? T("Dock.Tab.ChatNew").arg(n) : T("Dock.Tab.Chat"));
		const QSize s = badge_->sizeHint();
		const int textW = chatTabButton_->fontMetrics().horizontalAdvance(chatTabButton_->text());
		badge_->setGeometry(chatTabButton_->width() / 2 + textW / 2 + 7,
				    (chatTabButton_->height() - s.height()) / 2, s.width(), s.height());
	});

	OutputManager &om = OutputManager::instance();
	connect(&om, &OutputManager::changed, this, &BluFoxDock::refresh);
	connect(&om, &OutputManager::liveChanged, this, [this] { updateChatPolling(); });

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::summaryUpdated, this, &BluFoxDock::refresh);
	connect(&SceneSync::instance(), &SceneSync::changed, this, &BluFoxDock::refresh);
	connect(&api, &BluFoxApi::avatarUpdated, this, &BluFoxDock::refresh);
	connect(&api, &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		if (signedIn)
			tokenRejected_ = false;
		refresh();
		updateChatPolling();
	});
	connect(&api, &BluFoxApi::tokenRejected, this, [this] {
		tokenRejected_ = true;
		refresh();
	});
	connect(&api, &BluFoxApi::actionFinished, this, [this](const QString &action, bool ok, const QString &textKey) {
		if (action == QLatin1String("clip") && ok) {
			// The button answers for 1.5 s; nothing else on the dock moves.
			clip_->setText(T("Dock.Clipped"));
			clip_->setIcon(lineIconSet(QStringLiteral("check"), colors_.ok));
			setButtonKind(clip_, "clipped");
			clip_->setAccessibleName(T("Dock.Clipped"));
			clipTimer_.start();
			return;
		}
		flash(T(textKey));
	});
	clipTimer_.setSingleShot(true);
	clipTimer_.setInterval(1500);
	connect(&clipTimer_, &QTimer::timeout, this, [this] {
		clip_->setText(T("Dock.Clip"));
		clip_->setIcon(lineIconSet(QStringLiteral("clip"), colors_.text));
		setButtonKind(clip_, "secondary");
		clip_->setAccessibleName(T("Dock.Clip"));
	});

	connect(&UpdateCheck::instance(), &UpdateCheck::updateAvailable, this, [this] { refresh(); });
	connect(&Updater::instance(), &Updater::changed, this, &BluFoxDock::refresh);

	clock_.setInterval(1000);
	connect(&clock_, &QTimer::timeout, this, [this] {
		const qint64 since = OutputManager::instance().liveSinceMs();
		if (live_)
			bigState_->setText(QString::fromStdString(
				formatClock(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0)));
	});

	applyTheme();
	setDetailsOpen(Config::instance().dockDetailsOpen, false);
	refresh();
	updateChatPolling();
}

QWidget *BluFoxDock::buildStreamPage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	// One column, top to bottom: band, notices, every platform row at its
	// full height, then the buttons. When the dock is too short, all of it
	// scrolls together and only the buttons are pinned under it.
	scroll_ = new QScrollArea(page);
	scroll_->setWidgetResizable(true);
	scroll_->setFrameShape(QFrame::NoFrame);
	scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll_);
	content->setObjectName(QStringLiteral("scrollContent"));
	scroll_->setWidget(content);
	auto *column = new QVBoxLayout(content);
	column->setContentsMargins(0, 0, 0, 0);
	column->setSpacing(0);

	// The status band: the one bold thing, readable from across the room.
	band_ = new QFrame(content);
	band_->setObjectName(QStringLiteral("statusBand"));
	band_->setProperty("live", false);
	auto *bandLayout = new QVBoxLayout(band_);
	bandLayout->setContentsMargins(16, 10, 10, 14);
	bandLayout->setSpacing(2);
	auto *head = new QHBoxLayout();
	head->setSpacing(8);
	bandTopHost_ = new QWidget(band_);
	auto *topRow = new QHBoxLayout(bandTopHost_);
	topRow->setContentsMargins(0, 0, 0, 0);
	topRow->setSpacing(7);
	liveDot_ = new Dot(9, bandTopHost_);
	liveDot_->setColor(Qt::white);
	bandAvatar_ = new QLabel(bandTopHost_);
	bandAvatar_->setFixedSize(20, 20);
	bandTop_ = makeLabel(QString(), "bandTop", bandTopHost_);
	bandTop_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	topRow->addWidget(liveDot_, 0, Qt::AlignVCenter);
	topRow->addWidget(bandAvatar_, 0, Qt::AlignVCenter);
	topRow->addWidget(bandTop_, 1);
	head->addWidget(bandTopHost_, 1);
	bandRight_ = makeLabel(QString(), "bandRight", band_);
	head->addWidget(bandRight_);
	more_ = new QToolButton(band_);
	more_->setObjectName(QStringLiteral("more"));
	more_->setPopupMode(QToolButton::InstantPopup);
	more_->setFocusPolicy(Qt::StrongFocus);
	keyboardFocusRing(more_);
	more_->setCursor(Qt::PointingHandCursor);
	more_->setIconSize(QSize(20, 20));
	describe(more_, T("Dock.More"), T("Dock.More.Tip"));
	menu_ = new QMenu(more_);
	more_->setMenu(menu_);
	connect(menu_, &QMenu::aboutToShow, this, &BluFoxDock::buildMenu);
	head->addWidget(more_);
	bandLayout->addLayout(head);
	bigState_ = makeLabel(QString(), "bigState", band_);
	bigState_->setAccessibleName(T("Dock.State"));
	bandLayout->addWidget(bigState_);
	bandSub_ = makeLabel(QString(), "bandSub", band_);
	bandLayout->addWidget(bandSub_);
	column->addWidget(band_);

	flow_ = new QWidget(content);
	flowLayout_ = new QVBoxLayout(flow_);
	flowLayout_->setContentsMargins(12, 12, 12, 14);
	flowLayout_->setSpacing(12);
	auto *middle = flowLayout_;
	QWidget *host = flow_;
	noticeLayout_ = new QVBoxLayout();
	notice_ = new Notice(host);
	notice_->hide();
	noticeLayout_->addWidget(notice_);
	// "New layout from BluFox": a layout sent from the web, applied only on a yes.
	layoutCard_ = new QFrame(host);
	layoutCard_->setObjectName(QStringLiteral("layoutCard"));
	layoutCard_->setAccessibleName(T("Scenes.New.Title"));
	auto *lc = new QVBoxLayout(layoutCard_);
	lc->setContentsMargins(14, 14, 14, 14);
	lc->setSpacing(12);
	auto *lcHead = new QHBoxLayout();
	lcHead->setSpacing(10);
	layoutFox_ = new QLabel(layoutCard_);
	layoutFox_->setFixedSize(26, 26);
	lcHead->addWidget(layoutFox_);
	lcHead->addWidget(makeLabel(T("Scenes.New.Title"), "layoutTitle", layoutCard_), 1);
	lc->addLayout(lcHead);
	layoutThumb_ = new QLabel(layoutCard_);
	layoutThumb_->setAlignment(Qt::AlignLeft);
	lc->addWidget(layoutThumb_);
	layoutText_ = makeLabel(QString(), "layoutText", layoutCard_, true);
	lc->addWidget(layoutText_);
	auto *lcButtons = new QHBoxLayout();
	lcButtons->setSpacing(8);
	layoutApply_ = makeButton(T("Scenes.New.Apply"), "primary", 40, layoutCard_);
	auto *notNow = makeButton(T("Common.NotNow"), "quiet", 40, layoutCard_);
	setTone(notNow, "text");
	lcButtons->addWidget(layoutApply_);
	lcButtons->addWidget(notNow);
	lcButtons->addStretch(1);
	lc->addLayout(lcButtons);
	connect(layoutApply_, &QPushButton::clicked, this, [this] {
		SceneSync::instance().applyLayout();
		flash(T("Scenes.New.Applied"));
	});
	connect(notNow, &QPushButton::clicked, this, [] { SceneSync::instance().dismissLayout(); });
	layoutCard_->hide();
	noticeLayout_->addWidget(layoutCard_);
	middle->addLayout(noticeLayout_);

	list_ = new QFrame(host);
	list_->setObjectName(QStringLiteral("platformList"));
	rowsLayout_ = new QVBoxLayout(list_);
	rowsLayout_->setContentsMargins(0, 0, 0, 0);
	rowsLayout_->setSpacing(0);
	middle->addWidget(list_);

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
	middle->addWidget(emptyCard_);

	// Go live, Add a platform, or Clip, Marker and End stream while live.
	actionBar_ = new QWidget(host);
	auto *bl = new QVBoxLayout(actionBar_);
	bl->setContentsMargins(0, 0, 0, 0);
	bl->setSpacing(12);
	goLive_ = makeButton(T("Dock.GoLive"), "primary", 48, actionBar_);
	goLive_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(goLive_, T("Dock.GoLive"), T("Dock.GoLive.Tip"));
	connect(goLive_, &QPushButton::clicked, this, &BluFoxDock::goLive);
	bl->addWidget(goLive_);
	addPlatform_ = makeButton(T("Dock.AddPlatform"), "primary", 48, actionBar_);
	addPlatform_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(addPlatform_, &QPushButton::clicked, this, [this] { openWizard(1); });
	bl->addWidget(addPlatform_);

	liveActions_ = new QWidget(actionBar_);
	auto *la = new QVBoxLayout(liveActions_);
	la->setContentsMargins(0, 0, 0, 0);
	la->setSpacing(10);
	auto *clipRow = new QHBoxLayout();
	clipRow->setSpacing(8);
	clip_ = makeButton(T("Dock.Clip"), "secondary", 42, liveActions_, QStringLiteral("clip"));
	marker_ = makeButton(T("Dock.Marker"), "secondary", 42, liveActions_, QStringLiteral("marker"));
	describe(clip_, T("Dock.Clip"), T("Dock.Clip.Tip"));
	describe(marker_, T("Dock.Marker"), T("Dock.Marker.Tip"));
	for (QPushButton *b : {clip_, marker_}) {
		b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		clipRow->addWidget(b, 1);
	}
	connect(clip_, &QPushButton::clicked, this, [this] {
		if (!clipTimer_.isActive())
			BluFoxApi::instance().createClip();
	});
	connect(marker_, &QPushButton::clicked, this, [] { BluFoxApi::instance().addMarker(); });
	la->addLayout(clipRow);
	end_ = makeButton(T("Dock.End"), "end", 46, liveActions_);
	end_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(end_, T("Dock.End"), T("Dock.End.Tip"));
	connect(end_, &QPushButton::clicked, this, &BluFoxDock::askEndStream);
	la->addWidget(end_);
	bl->addWidget(liveActions_);
	middle->addWidget(actionBar_);

	// One quiet line invites to connect BluFox; streaming works without it.
	connectLine_ = new QPushButton(host);
	connectLine_->setObjectName(QStringLiteral("connectLine"));
	connectLine_->setCursor(Qt::PointingHandCursor);
	connectLine_->setFocusPolicy(Qt::StrongFocus);
	keyboardFocusRing(connectLine_);
	describe(connectLine_, T("Dock.Connect"), T("Dock.Connect.Sub"));
	auto *cl = new QHBoxLayout(connectLine_);
	cl->setContentsMargins(12, 6, 12, 6);
	cl->setSpacing(10);
	connectFox_ = new QLabel(connectLine_);
	connectFox_->setFixedSize(24, 24);
	connectFox_->setAttribute(Qt::WA_TransparentForMouseEvents);
	auto *ct = new QVBoxLayout();
	ct->setSpacing(1);
	auto *connectTitle = makeLabel(T("Dock.Connect"), "connectTitle", connectLine_);
	auto *connectSub = makeLabel(T("Dock.Connect.Sub"), "muted", connectLine_);
	connectTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
	connectSub->setAttribute(Qt::WA_TransparentForMouseEvents);
	ct->addWidget(connectTitle);
	ct->addWidget(connectSub);
	connectChevron_ = new QLabel(connectLine_);
	connectChevron_->setFixedSize(16, 16);
	connectChevron_->setAttribute(Qt::WA_TransparentForMouseEvents);
	cl->addWidget(connectFox_);
	cl->addLayout(ct, 1);
	cl->addWidget(connectChevron_);
	connectLine_->setMinimumHeight(48);
	connect(connectLine_, &QPushButton::clicked, this, &BluFoxDock::signIn);
	middle->addWidget(connectLine_);

	// While live: what Clip and Marker answered, and Details.
	liveExtras_ = new QWidget(host);
	auto *lx = new QVBoxLayout(liveExtras_);
	lx->setContentsMargins(0, 0, 0, 0);
	lx->setSpacing(10);
	feedback_ = makeLabel(QString(), "feedback", liveExtras_, true);
	feedback_->setAccessibleName(T("Dock.Feedback"));
	feedback_->hide();
	lx->addWidget(feedback_);
	detailsToggle_ = new Disclosure(T("Dock.Details"), liveExtras_);
	describe(detailsToggle_, T("Dock.Details"), T("Dock.Details.Tip"));
	connect(detailsToggle_, &Disclosure::toggled, this, [this](bool open) { setDetailsOpen(open, true); });
	lx->addWidget(detailsToggle_);

	details_ = new QFrame(liveExtras_);
	details_->setObjectName(QStringLiteral("detailsPanel"));
	auto *dl = new QVBoxLayout(details_);
	dl->setContentsMargins(14, 12, 14, 12);
	dl->setSpacing(10);
	dl->addWidget(detailRow(T("Dock.Details.Upload"), &uploadValue_, details_));
	uploadMeter_ = new QProgressBar(details_);
	uploadMeter_->setObjectName(QStringLiteral("meter"));
	uploadMeter_->setTextVisible(false);
	uploadMeter_->setRange(0, 100);
	uploadMeter_->setAccessibleName(T("Dock.Details.Upload"));
	dl->addWidget(uploadMeter_);
	dl->addWidget(detailRow(T("Dock.Details.Dropped"), &droppedValue_, details_));
	// Where frames get lost and what helps, in plain words.
	dropAdvice_ = makeLabel(QString(), "body", details_, true);
	dropAdvice_->hide();
	dl->addWidget(dropAdvice_);
	chatRow_ = detailRow(T("Dock.Details.Chat"), &chatValue_, details_);
	adRow_ = detailRow(T("Dock.Details.NextAd"), &adValue_, details_);
	momentsRow_ = detailRow(T("Dock.Details.Moments"), &momentsValue_, details_);
	raidRow_ = detailRow(T("Dock.Details.Raid"), &raidValue_, details_);
	for (QWidget *w : {chatRow_, adRow_, momentsRow_, raidRow_})
		dl->addWidget(w);
	lx->addWidget(details_);
	middle->addWidget(liveExtras_);
	column->addWidget(flow_);
	// Room left over goes below everything, never between the parts.
	column->addStretch(1);
	layout->addWidget(scroll_, 1);

	// Only when the column doesn't fit: the buttons, pinned under it.
	pinBar_ = new QFrame(page);
	pinBar_->setObjectName(QStringLiteral("pinnedBar"));
	pinLayout_ = new QVBoxLayout(pinBar_);
	pinLayout_->setContentsMargins(12, 12, 12, 14);
	pinLayout_->setSpacing(0);
	pinBar_->hide();
	layout->addWidget(pinBar_);
	content->installEventFilter(this);
	page->installEventFilter(this);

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

void BluFoxDock::buildMenu()
{
	menu_->clear();
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	const ChannelSummary &summary = BluFoxApi::instance().summary();
	const QColor ic = colors_.text2;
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
	if (signedIn && summary.valid && summary.canTitle)
		menu_->addAction(lineIconSet(QStringLiteral("title"), ic), T("Menu.SetTitle"), this,
				 &BluFoxDock::setTitle);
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
	updateChatPolling();
}

void BluFoxDock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	dockVisible_ = false;
	updateChatPolling();
}

void BluFoxDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	refreshLayout();
	if (sheet_->isVisible()) {
		scrim_->setGeometry(streamPage_->rect().adjusted(0, bandBottom(), 0, 0));
		const int h = sheet_->sizeHint().height();
		sheet_->setGeometry(12, qMax(bandBottom() + 12, (streamPage_->height() - h) / 2),
				    streamPage_->width() - 24, h);
	}
	emit chat_->unreadChanged(chat_->unread());
	queuePin();
}

bool BluFoxDock::eventFilter(QObject *watched, QEvent *event)
{
	// The column's height changed (a notice, a row, Details) or the page's.
	if ((watched == scroll_->widget() && event->type() == QEvent::LayoutRequest) ||
	    (watched == streamPage_ && (event->type() == QEvent::Resize || event->type() == QEvent::Show)))
		queuePin();
	return QWidget::eventFilter(watched, event);
}

int BluFoxDock::bandBottom() const
{
	// The band scrolls with the column: where its bottom is now, at least 0.
	return qMax(0, band_->mapTo(streamPage_, QPoint(0, band_->height())).y());
}

void BluFoxDock::queuePin()
{
	if (pinQueued_)
		return;
	pinQueued_ = true;
	QTimer::singleShot(0, this, [this] {
		pinQueued_ = false;
		updatePin();
	});
}

void BluFoxDock::updatePin()
{
	// The buttons stay right under the list while the whole column fits, and
	// are pinned under the scrolling column when it doesn't. Measured at the
	// full width without a scroll bar, so the answer is the same in both states.
	const bool hasAction = !goLive_->isHidden() || !addPlatform_->isHidden() || !liveActions_->isHidden();
	bool pin = false;
	if (hasAction && streamPage_->isVisible()) {
		QLayout *column = scroll_->widget()->layout();
		const int w = scroll_->width();
		int need = column->hasHeightForWidth() ? column->totalHeightForWidth(w)
						       : column->totalSizeHint().height();
		if (pinned_)
			need += flowLayout_->spacing() + actionBar_->sizeHint().height();
		pin = need > streamPage_->height();
	}
	if (pin == pinned_) {
		pinBar_->setVisible(pinned_);
		return;
	}
	QWidget *focus = QApplication::focusWidget();
	const bool keepFocus = focus && actionBar_->isAncestorOf(focus);
	pinned_ = pin;
	if (pin) {
		flowLayout_->removeWidget(actionBar_);
		pinLayout_->addWidget(actionBar_);
	} else {
		pinLayout_->removeWidget(actionBar_);
		flowLayout_->insertWidget(flowLayout_->indexOf(emptyCard_) + 1, actionBar_);
	}
	actionBar_->show();
	pinBar_->setVisible(pin);
	if (keepFocus && focus->isVisible())
		focus->setFocus(Qt::OtherFocusReason);
}

void BluFoxDock::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && sheet_->isVisible()) {
		closeSheet(); // Escape keeps streaming
		return;
	}
	QWidget::keyPressEvent(event);
}

void BluFoxDock::setChatDocked(bool docked)
{
	chatDocked_ = docked;
	if (docked && chatTab_)
		setTab(false);
	refreshLayout();
	updateChatPolling();
}

void BluFoxDock::setTab(bool chat)
{
	chatTab_ = chat && !chatDocked_;
	streamTabButton_->setChecked(!chatTab_);
	chatTabButton_->setChecked(chatTab_);
	refreshLayout();
	if (chatTab_)
		chat_->markRead();
	emit chat_->unreadChanged(chat_->unread());
	updateChatPolling();
}

void BluFoxDock::refreshLayout()
{
	// From 760 px the chat moves into a second column and the tabs hide.
	const bool wide = width() >= kWideFrom && !chatDocked_;
	if (wide != wide_) {
		wide_ = wide;
		chat_->setMode(wide ? ChatPanel::Mode::Column : ChatPanel::Mode::Tab);
		streamColumn_->setObjectName(wide ? QStringLiteral("wideColumn") : QString());
		repolish(streamColumn_);
	}
	tabs_->setVisible(!wide_ && !chatDocked_);
	if (wide_) {
		streamColumn_->setFixedWidth(kStreamColumn);
		streamColumn_->show();
		chat_->show();
	} else {
		streamColumn_->setMinimumWidth(0);
		streamColumn_->setMaximumWidth(QWIDGETSIZE_MAX);
		streamColumn_->setVisible(!chatTab_);
		chat_->setVisible(chatTab_);
	}
	queuePin();
}

void BluFoxDock::updateChatPolling()
{
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	// The separate chat dock counts as shown while it is open.
	const bool chatShown = chatDocked_ || (dockVisible_ && (wide_ || chatTab_));
	// While live the list also fills behind the Stream tab, for the count on
	// the Chat tab. Offline, BluFox is asked for chat only while it is shown.
	BluFoxApi::instance().setChatActive(signedIn && (chatShown || (dockVisible_ && live_)));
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
	connectFox_->setPixmap(foxMark(24, dpr));
	connectChevron_->setPixmap(lineIcon(QStringLiteral("chevr"), c.text3, 16, dpr));
	clip_->setIcon(lineIconSet(QStringLiteral("clip"), c.text));
	marker_->setIcon(lineIconSet(QStringLiteral("marker"), c.text));
	clip_->setIconSize(QSize(16, 16));
	marker_->setIconSize(QSize(16, 16));
	detailsToggle_->setColors(c.text2, c.text3, c.focus);
	chat_->applyTheme(c);
	for (auto &entry : rows_) {
		if (entry.second.toggle)
			entry.second.toggle->setColors(c.ember, c.dark ? QColor(0x4a, 0x4f, 0x5e) : c.buttonBorder,
						       c.focus);
	}
	refresh();
}

QString BluFoxDock::formatNumber(int n) const
{
	return QLocale(QString::fromUtf8(obs_get_locale())).toString(n);
}

BluFoxDock::Row &BluFoxDock::rowFor(const QString &key)
{
	auto it = rows_.find(key);
	if (it != rows_.end())
		return it->second;
	Row r;
	r.row = new PlatformRow(58, list_);
	r.toggle = new Switch(r.row);
	r.toggle->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			    colors_.focus);
	r.status = new StatusWord(r.row);
	r.fix = makeButton(T("Dock.Fix"), "secondary", 34, r.row);
	r.start = makeButton(T("Dock.Start"), "quiet", 34, r.row);
	r.row->right()->addWidget(r.status);
	r.row->right()->addWidget(r.fix);
	r.row->right()->addWidget(r.start);
	r.row->right()->addWidget(r.toggle);
	const QString id = key == QLatin1String("__main__") ? QString() : key;
	connect(r.toggle, &Switch::clicked, this, [this, id](bool on) {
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
	connect(r.start, &QPushButton::clicked, this, [id] {
		if (id.isEmpty())
			obs_frontend_streaming_start();
		else
			OutputManager::instance().start(id);
	});
	return rows_.emplace(key, r).first->second;
}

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
		updateChatPolling();
		if (!live && sheet_->isVisible())
			closeSheet();
	}
	refreshBand(statuses, live);
	// The notice first: the Twitch note also names the qualities in the rows.
	refreshNotice(statuses, live);
	refreshLayoutCard(live);
	refreshRows(statuses, live);
	refreshActions(statuses, live);
	refreshDetails(statuses);
	queuePin();
}

void BluFoxDock::refreshBand(const QVector<OutputStatus> &statuses, bool live)
{
	if (band_->property("live").toBool() != live) {
		band_->setProperty("live", live);
		// The colour change is a state change, not decoration: no animation
		// needed to read it, and it is instant with reduced motion anyway.
		repolish(band_);
		for (QWidget *w : band_->findChildren<QWidget *>())
			repolish(w);
		more_->setIcon(lineIconSet(QStringLiteral("dots"), live ? colors_.onLive : colors_.text2));
	}
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &summary = api.summary();
	const bool signedIn = api.isSignedIn();

	int ready = 0, starting = 0, liveCount = 0, total = 0;
	for (const OutputStatus &s : statuses) {
		if (s.isMain) {
			if (!s.notSetUp && (Config::instance().mainWithGoLive || active(s.state)))
				++ready;
		} else {
			const Destination *d = Config::instance().find(s.id);
			if (d && d->startWithObs && d->enabled && Config::instance().hasKey(d->id))
				++ready;
		}
		if (s.state == OutputState::Starting)
			++starting;
		if (s.state == OutputState::Live)
			++liveCount;
		if (s.state != OutputState::Off)
			++total;
	}

	liveDot_->setVisible(live);
	if (live) {
		bandAvatar_->hide();
		bandTop_->setText(T("Dock.Live"));
		const bool onlyStarting = starting > 0 && liveCount == 0;
		if (onlyStarting)
			bandSub_->setText(total == 1 ? T("Dock.StartingOne") : T("Dock.StartingMany").arg(total));
		else if (liveCount == total)
			bandSub_->setText(liveCount == 1 ? T("Dock.OnOne") : T("Dock.OnMany").arg(liveCount));
		else
			bandSub_->setText(T("Dock.OnSome").arg(liveCount).arg(total));
		if (onlyStarting)
			bandRight_->setText(T("Dock.GoingLive"));
		else if (signedIn && summary.valid && summary.viewers >= 0)
			bandRight_->setText(T("Dock.Watching").arg(formatNumber(summary.viewers)));
		else
			bandRight_->clear();
		const qint64 since = OutputManager::instance().liveSinceMs();
		bigState_->setText(QString::fromStdString(
			formatClock(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0)));
		if (!clock_.isActive())
			clock_.start();
	} else {
		clock_.stop();
		bigState_->setText(T("Dock.Offline"));
		bandRight_->clear();
		if (signedIn && summary.valid && !summary.displayName.isEmpty()) {
			bandAvatar_->setPixmap(
				avatarPixmap(api.avatar(), summary.displayName, 20, devicePixelRatioF()));
			bandAvatar_->show();
			bandTop_->setText(summary.displayName);
		} else {
			bandAvatar_->hide();
			bandTop_->setText(signedIn ? T("Dock.Connected") : T("Dock.NotConnected"));
		}
		if (ready == 0)
			bandSub_->setText(T("Dock.NoPlatforms"));
		else
			bandSub_->setText(ready == 1 ? T("Dock.ReadyOne") : T("Dock.ReadyMany").arg(ready));
	}
	bandRight_->setVisible(!bandRight_->text().isEmpty());
	bandTop_->setToolTip(bandTop_->text());
	bigState_->setAccessibleDescription(bigState_->text() + QStringLiteral(". ") + bandSub_->text());
	band_->setAccessibleName(bigState_->text() + QStringLiteral(", ") + bandSub_->text());
}

void BluFoxDock::refreshRows(const QVector<OutputStatus> &statuses, bool live)
{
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
		const QColor stateCol = stateColor(colors_, s.state);

		QString sub;
		const char *tone = "";
		bool spin = false;
		bool showToggle = false, showStatus = false, showFix = false, showStart = false;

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
			switch (s.state) {
			case OutputState::Live:
				showStatus = true;
				r.status->set(T("State.Live"), "ok", stateCol, false);
				break;
			case OutputState::Starting:
			case OutputState::Stopping:
				showStatus = true;
				r.status->set(stateText(s.state), "warn", stateCol, true);
				break;
			case OutputState::Reconnecting:
				sub = T("State.Reconnecting");
				tone = "warn";
				spin = true;
				break;
			case OutputState::Error:
				sub = s.lastError.isEmpty() ? T("State.Error") : s.lastError;
				tone = "bad";
				showFix = true;
				break;
			case OutputState::Off:
				showStatus = true;
				r.status->set(T("State.Off"), "idle", colors_.idle, false);
				// Not part of this stream: it can still join.
				showStart = s.isMain ? !s.notSetUp : (d && Config::instance().hasKey(d->id));
				if (!included)
					sub = QString();
				break;
			}
		}
		r.row->setSub(sub, tone, spin, colors_.warn);
		r.toggle->setVisible(showToggle);
		r.status->setVisible(showStatus);
		r.fix->setVisible(showFix);
		r.start->setVisible(showStart);
		if (showToggle) {
			const QSignalBlocker block(r.toggle);
			r.toggle->setChecked(included);
			r.toggle->setAccessibleName(T("Dock.Include").arg(name));
			r.toggle->setToolTip(T("Dock.Include.Tip").arg(name));
		}
		describe(r.fix, T("Dock.Fix"), s.isMain ? T("Dock.Fix.Main") : T("Dock.Fix.Tip").arg(name));
		describe(r.start, T("Dock.Start"), T("Dock.Start.Tip").arg(name));
		const QString word = showStatus ? r.status->accessibleName() : QString();
		r.row->setAccessibleName(QStringList({name, sub, word}).join(QStringLiteral(". ")).trimmed());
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

void BluFoxDock::refreshNotice(const QVector<OutputStatus> &statuses, bool live)
{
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

void BluFoxDock::refreshLayoutCard(bool live)
{
	SceneSync &sync = SceneSync::instance();
	const bool offer = !live && BluFoxApi::instance().liveAvailable() && sync.layoutOffered();
	if (!offer) {
		if (layoutCard_->isVisible() && layoutCard_->isAncestorOf(focusWidget()))
			setFocus(Qt::OtherFocusReason);
		layoutCard_->hide();
		return;
	}
	const ApplyReport r = sync.offeredChanges();
	QStringList parts;
	for (const QString &k : r.added)
		parts << T("Scenes.New.Added").arg(T(k));
	for (const QString &k : r.removed)
		parts << T("Scenes.New.Removed").arg(T(k));
	QString text = parts.isEmpty() ? T("Scenes.New.Same") : parts.join(QStringLiteral(", "));
	text = T("Scenes.New.Text").arg(text);
	if (r.keptMoved > 0)
		text += QLatin1Char(' ') + T("Scenes.New.Kept");
	layoutText_->setText(text);
	const qreal dpr = devicePixelRatioF();
	layoutFox_->setPixmap(foxMark(26, dpr));
	PlanInput in;
	in.templates = {SceneTemplate::Gameplay};
	in.camera = true;
	in.overlays = planOverlays(sync.layout());
	const PlanResult plan = planScenes(in);
	const int w = qMax(120, layoutCard_->width() - 28);
	if (!plan.scenes.empty())
		layoutThumb_->setPixmap(scenePixmap(plan.scenes.front(), qMin(w, 300), dpr));
	layoutApply_->setAccessibleDescription(text);
	layoutCard_->show();
}

void BluFoxDock::refreshActions(const QVector<OutputStatus> &statuses, bool live)
{
	const Config &cfg = Config::instance();
	const BluFoxApi &api = BluFoxApi::instance();
	const bool signedIn = api.isSignedIn();
	const ChannelSummary &summary = api.summary();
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

	// The button that was pressed goes away: keep the focus in the dock
	// instead of letting it jump to a row's button.
	if (live && goLive_->hasFocus())
		setFocus(Qt::OtherFocusReason);
	goLive_->setVisible(!live && ready > 0);
	// While the layout card asks, its Apply is the one ember button.
	setButtonKind(goLive_, layoutCard_->isHidden() ? "primary" : "secondary");
	addPlatform_->setVisible(!live && noPlatforms);
	connectLine_->setVisible(!live && !signedIn);
	list_->setVisible(!noPlatforms || live);
	// Go live would do nothing: say so instead of showing a dead button.
	if (!live && noPlatforms) {
		emptyTitle_->setText(T("Dock.Empty.Title"));
		emptyText_->setText(T("Dock.Empty.Text"));
		emptyCard_->show();
	} else if (!live && ready == 0) {
		emptyTitle_->setText(T("Dock.NoneOn.Title"));
		emptyText_->setText(T("Dock.NoneOn.Text"));
		emptyCard_->show();
	} else {
		emptyCard_->hide();
	}

	liveActions_->setVisible(live);
	liveExtras_->setVisible(live);
	// Clip and Marker stay hidden until they can work.
	clip_->setVisible(live && signedIn && summary.valid && summary.canClip);
	marker_->setVisible(live && signedIn && summary.valid && summary.canMarker);
	if (live) {
		QStringList names;
		for (const OutputStatus &s : statuses)
			if (s.state != OutputState::Off)
				names << (s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name);
		end_->setAccessibleDescription(names.isEmpty() ? QString() : T("Dock.End.Desc").arg(joinNames(names)));
	}
}

void BluFoxDock::refreshDetails(const QVector<OutputStatus> &statuses)
{
	if (!live_)
		return;
	std::vector<OutputLoad> loads;
	int dropped = 0;
	QString advice;
	double worst = 0.0;
	for (const OutputStatus &s : statuses) {
		if (!running(s.state))
			continue;
		if (s.drops.cause != DropCause::None && s.drops.percent > worst) {
			worst = s.drops.percent;
			const QString pct = QString::number(s.drops.percent, 'f', 1);
			switch (s.drops.cause) {
			case DropCause::Network:
				advice = T("Drops.Network").arg(pct, s.name);
				break;
			case DropCause::Encoder:
				advice = s.hardwareEncoder ? T("Drops.EncoderHardware").arg(pct)
							   : T("Drops.EncoderSoftware").arg(pct);
				break;
			case DropCause::Render:
				advice = T("Drops.Render").arg(pct);
				break;
			case DropCause::None:
				break;
			}
		}
		OutputLoad l;
		l.videoKbps = s.video.bitrateKbps;
		l.audioKbps = s.audioKbps;
		l.isMain = s.isMain;
		l.running = true;
		loads.push_back(l);
		dropped += s.droppedFrames;
	}
	const UploadFigure fig = uploadFigure(loads);
	const int uploadKbps = Config::instance().uploadKbps;
	const bool uploadAtLeast = Config::instance().uploadAtLeast;
	const QString inUse = QString::number(fig.kbps / 1000.0, 'f', 1);
	if (uploadKbps > 0) {
		uploadValue_->setText(T(uploadAtLeast ? "Dock.Details.UploadOfAtLeast" : "Dock.Details.UploadOf")
					      .arg(inUse, QString::number(uploadKbps / 1000.0, 'f', 0)));
		const int pct = qBound(0, fig.kbps * 100 / uploadKbps, 100);
		uploadMeter_->setValue(pct);
		// Against a lower bound, only more than the test carried is a warning.
		setTone(uploadMeter_,
			uploadVerdict(fig.kbps, uploadKbps,
				      uploadAtLeast ? UploadBound::AtLeast : UploadBound::Measured) == UploadVerdict::Ok
				? ""
				: "warn");
		uploadMeter_->show();
	} else {
		uploadValue_->setText(T("Dock.Details.UploadMbps").arg(inUse));
		uploadMeter_->hide();
	}
	uploadMeter_->setAccessibleDescription(uploadValue_->text());
	droppedValue_->setText(formatNumber(dropped));
	dropAdvice_->setText(advice);
	dropAdvice_->setVisible(!advice.isEmpty());

	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	const bool known = api.isSignedIn() && s.valid;
	chatRow_->setVisible(known && s.chatPerMinute >= 0);
	chatValue_->setText(T("Dock.Details.ChatRate").arg(formatNumber(qMax(0, s.chatPerMinute))));
	QString ad;
	if (known && s.nextAdAt.isValid()) {
		const qint64 secs = QDateTime::currentDateTimeUtc().secsTo(s.nextAdAt);
		ad = secs > 0 ? T("Dock.Details.InMinutes").arg((secs + 59) / 60) : T("Dock.AdNow");
	}
	adRow_->setVisible(!ad.isEmpty());
	adValue_->setText(ad);
	momentsRow_->setVisible(known && s.momentsToday >= 0);
	momentsValue_->setText(formatNumber(qMax(0, s.momentsToday)));
	raidRow_->setVisible(known && s.lastRaid.has_value());
	if (known && s.lastRaid)
		raidValue_->setText(
			s.lastRaid->from.isEmpty()
				? T("Dock.Details.RaidAnonymous").arg(formatNumber(s.lastRaid->viewers))
				: T("Dock.Details.RaidFrom").arg(s.lastRaid->from, formatNumber(s.lastRaid->viewers)));
	details_->setAccessibleDescription(uploadValue_->text());
}

void BluFoxDock::setDetailsOpen(bool open, bool animate)
{
	if (detailsToggle_->isChecked() != open) {
		const QSignalBlocker block(detailsToggle_);
		detailsToggle_->setChecked(open);
	}
	Config &cfg = Config::instance();
	if (cfg.dockDetailsOpen != open) {
		cfg.dockDetailsOpen = open;
		cfg.save();
	}
	if (!animate || reducedMotion() || !isVisible()) {
		details_->setMaximumHeight(QWIDGETSIZE_MAX);
		details_->setVisible(open);
		return;
	}
	// One movement: height and content together, 200 ms ease-out.
	details_->show();
	const int full = details_->sizeHint().height();
	auto *anim = new QPropertyAnimation(details_, "maximumHeight", details_);
	anim->setDuration(200);
	anim->setEasingCurve(QEasingCurve::OutCubic);
	anim->setStartValue(open ? 0 : full);
	anim->setEndValue(open ? full : 0);
	connect(anim, &QPropertyAnimation::finished, details_, [this, open] {
		details_->setMaximumHeight(QWIDGETSIZE_MAX);
		details_->setVisible(open);
	});
	anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void BluFoxDock::goLive()
{
	// Go live starts OBS's own stream and every switched-on platform together.
	Config &cfg = Config::instance();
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
	scrim_->setGeometry(streamPage_->rect().adjusted(0, bandBottom(), 0, 0));
	scrim_->show();
	scrim_->raise();
	const int w = streamPage_->width() - 24;
	sheet_->setFixedWidth(w);
	const int h = sheet_->sizeHint().height();
	sheet_->setGeometry(12, qMax(bandBottom() + 12, (streamPage_->height() - h) / 2), w, h);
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
	else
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

void BluFoxDock::setTitle()
{
	bool ok = false;
	const QString title = QInputDialog::getText(this, T("Menu.SetTitle"), T("Dock.SetTitle.Prompt"),
						    QLineEdit::Normal, BluFoxApi::instance().summary().title, &ok);
	if (ok && !title.trimmed().isEmpty())
		BluFoxApi::instance().setTitle(title.trimmed());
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

void BluFoxDock::flash(const QString &text)
{
	feedback_->setText(text);
	feedback_->setAccessibleDescription(text);
	feedback_->show();
	QTimer::singleShot(4000, feedback_, &QWidget::hide);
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
