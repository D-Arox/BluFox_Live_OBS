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
#include <QInputDialog>
#include <QKeyEvent>
#include <QLocale>
#include <QPropertyAnimation>
#include <QResizeEvent>

namespace blufox {

namespace {

constexpr int kWideFrom = 760;
constexpr int kHomeColumn = 380;
// The page keeps at least this much next to the open sidebar; in a narrower
// dock the sidebar is a slim rail and opens over the page.
constexpr int kMinPage = 280;
// The live view's scene buttons: at most this many (OBS's scene list has the rest).
constexpr int kMaxSceneButtons = 9;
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

QString countText(int n, const char *one, const char *many)
{
	return n == 1 ? T(one) : T(many).arg(n);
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

// OBS's scenes, in its order, and the current one.
QStringList obsSceneNames(QString *current)
{
	QStringList names;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; ++i)
		names << QString::fromUtf8(obs_source_get_name(list.sources.array[i]));
	obs_frontend_source_list_free(&list);
	if (current) {
		current->clear();
		if (obs_source_t *scene = obs_frontend_get_current_scene()) {
			*current = QString::fromUtf8(obs_source_get_name(scene));
			obs_source_release(scene);
		}
	}
	return names;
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
	outer->addWidget(buildHeader());

	// The sidebar lies on the body; a spacer in the row keeps its room. In a
	// narrow dock the spacer stays slim and the open sidebar covers the page.
	body_ = new QWidget(this);
	bodyRow_ = new QHBoxLayout(body_);
	bodyRow_->setContentsMargins(0, 0, 0, 0);
	bodyRow_->setSpacing(0);
	railSpace_ = new QWidget(body_);
	bodyRow_->addWidget(railSpace_);
	// Made before the pages, so Tab reaches the sidebar right after the header.
	rail_ = new NavRail(body_);
	rail_->addPage(QStringLiteral("home"), QStringLiteral("home"), T("Rail.Home"));
	rail_->addPage(QStringLiteral("scenes"), QStringLiteral("film"), T("Rail.Scenes"));
	rail_->addPage(QStringLiteral("chat"), QStringLiteral("chat"), T("Rail.Chat"));
	rail_->addAction(QStringLiteral("settings"), QStringLiteral("gear"), T("Menu.Settings"));
	rail_->setCurrent(QStringLiteral("home"));
	pages_ = new QStackedWidget(body_);
	homePage_ = buildHomePage();
	scenesPage_ = buildScenesPage();
	chat_ = new ChatPanel(ChatPanel::Mode::Tab, pages_);
	pages_->addWidget(homePage_);
	pages_->addWidget(scenesPage_);
	pages_->addWidget(chat_);
	bodyRow_->addWidget(pages_, 1);
	outer->addWidget(body_, 1);
	body_->installEventFilter(this);
	connect(rail_, &NavRail::pageChosen, this, [this](const QString &id) {
		railPeek_ = false;
		showPage(id == QLatin1String("scenes") ? Page::Scenes
						       : (id == QLatin1String("chat") ? Page::Chat : Page::Home));
		applyRail(true);
	});
	connect(rail_, &NavRail::actionChosen, this, [this](const QString &) {
		railPeek_ = false;
		applyRail(true);
		openSettings();
	});
	connect(rail_, &NavRail::foldClicked, this, &BluFoxDock::foldClicked);
	connect(rail_, &NavRail::widthChanged, this, [this] { placeRail(); });

	connect(chat_, &ChatPanel::connectRequested, this, &BluFoxDock::signIn);
	connect(chat_, &ChatPanel::unreadChanged, this,
		[this](int n) { rail_->setBadge(QStringLiteral("chat"), page_ == Page::Chat || wide_ ? 0 : n); });

	OutputManager &om = OutputManager::instance();
	connect(&om, &OutputManager::changed, this, &BluFoxDock::refresh);
	connect(&om, &OutputManager::liveChanged, this, [this] { updateChatPolling(); });

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::summaryUpdated, this, &BluFoxDock::refresh);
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
		refreshEvent();
	});

	applyTheme();
	setDetailsOpen(Config::instance().dockDetailsOpen, false);
	refresh();
	applyRail(false);
	updateChatPolling();
}

QWidget *BluFoxDock::buildHeader()
{
	// The fox, "BluFox Live", LIVE while live, the channel and the "…" menu.
	header_ = new QFrame(this);
	header_->setObjectName(QStringLiteral("dockHeader"));
	auto *row = new QHBoxLayout(header_);
	row->setContentsMargins(12, 0, 8, 0);
	row->setSpacing(8);
	header_->setFixedHeight(44);
	headerFox_ = new QLabel(header_);
	headerFox_->setFixedSize(20, 20);
	row->addWidget(headerFox_, 0, Qt::AlignVCenter);
	brand_ = new QLabel(header_);
	brand_->setObjectName(QStringLiteral("brand"));
	brand_->setTextFormat(Qt::RichText);
	row->addWidget(brand_, 0, Qt::AlignVCenter);
	livePill_ = makeLabel(T("Dock.LivePill"), "livePill", header_);
	livePill_->setAlignment(Qt::AlignCenter);
	livePill_->hide();
	row->addWidget(livePill_, 0, Qt::AlignVCenter);
	row->addStretch(1);
	headerAvatar_ = new QLabel(header_);
	headerAvatar_->setFixedSize(22, 22);
	headerAvatar_->hide();
	row->addWidget(headerAvatar_, 0, Qt::AlignVCenter);
	headerName_ = makeLabel(QString(), "headerName", header_);
	// Its own width while there is room, less (cut off) when there isn't.
	headerName_->setMinimumWidth(1);
	row->addWidget(headerName_, 0, Qt::AlignVCenter);
	more_ = new QToolButton(header_);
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
	row->addWidget(more_, 0, Qt::AlignVCenter);
	return header_;
}

QWidget *BluFoxDock::buildHomePage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	// One column that scrolls as a whole; the main button (Go live, End
	// stream) stays below it, so it is never cut off or scrolled away.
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

	// While live: the red band, readable from across the room.
	band_ = new QFrame(content);
	band_->setObjectName(QStringLiteral("statusBand"));
	band_->setProperty("live", true);
	auto *bandLayout = new QVBoxLayout(band_);
	bandLayout->setContentsMargins(16, 12, 14, 14);
	bandLayout->setSpacing(2);
	auto *head = new QHBoxLayout();
	head->setSpacing(8);
	bandTopHost_ = new QWidget(band_);
	auto *topRow = new QHBoxLayout(bandTopHost_);
	topRow->setContentsMargins(0, 0, 0, 0);
	topRow->setSpacing(7);
	liveDot_ = new Dot(9, bandTopHost_);
	liveDot_->setColor(Qt::white);
	bandTop_ = makeLabel(QString(), "bandTop", bandTopHost_);
	bandTop_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	topRow->addWidget(liveDot_, 0, Qt::AlignVCenter);
	topRow->addWidget(bandTop_, 1);
	head->addWidget(bandTopHost_, 1);
	bandRight_ = makeLabel(QString(), "bandRight", band_);
	head->addWidget(bandRight_);
	bandLayout->addLayout(head);
	bigState_ = makeLabel(QString(), "bigState", band_);
	bigState_->setAccessibleName(T("Dock.State"));
	bandLayout->addWidget(bigState_);
	bandSub_ = makeLabel(QString(), "bandSub", band_, true);
	bandLayout->addWidget(bandSub_);
	band_->hide();
	column->addWidget(band_);

	flow_ = new QWidget(content);
	auto *middle = new QVBoxLayout(flow_);
	middle->setContentsMargins(12, 14, 12, 14);
	middle->setSpacing(12);
	QWidget *host = flow_;

	homeTitle_ = makeLabel(T("Home.Title"), "pageTitle", host, true);
	homeTitle_->setAccessibleName(T("Home.Title"));
	middle->addWidget(homeTitle_);

	noticeLayout_ = new QVBoxLayout();
	notice_ = new Notice(host);
	notice_->hide();
	noticeLayout_->addWidget(notice_);
	middle->addLayout(noticeLayout_);

	// "Ready when you are": only checks the plugin can really make.
	checks_ = new QWidget(host);
	auto *cl = new QVBoxLayout(checks_);
	cl->setContentsMargins(0, 0, 0, 0);
	cl->setSpacing(8);
	scenesCheck_ = new CheckRow(checks_);
	connectCheck_ = new CheckRow(checks_);
	speedCheck_ = new CheckRow(checks_);
	for (CheckRow *r : {scenesCheck_, connectCheck_, speedCheck_}) {
		r->hide();
		cl->addWidget(r);
	}
	middle->addWidget(checks_);

	streamTo_ = makeLabel(T("Home.StreamTo"), "sectionLabel", host);
	middle->addWidget(streamTo_);
	list_ = new QFrame(host);
	list_->setObjectName(QStringLiteral("platformList"));
	list_->setAccessibleName(T("Home.StreamTo"));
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

	// While live: Clip and Marker, big, right under the platforms.
	clipRow_ = new QWidget(host);
	auto *clipLayout = new QHBoxLayout(clipRow_);
	clipLayout->setContentsMargins(0, 0, 0, 0);
	clipLayout->setSpacing(10);
	clip_ = makeButton(T("Dock.Clip"), "secondary", 46, clipRow_, QStringLiteral("clip"));
	marker_ = makeButton(T("Dock.Marker"), "secondary", 46, clipRow_, QStringLiteral("marker"));
	describe(clip_, T("Dock.Clip"), T("Dock.Clip.Tip"));
	describe(marker_, T("Dock.Marker"), T("Dock.Marker.Tip"));
	for (QPushButton *b : {clip_, marker_}) {
		b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		clipLayout->addWidget(b, 1);
	}
	connect(clip_, &QPushButton::clicked, this, [this] {
		if (!clipTimer_.isActive())
			BluFoxApi::instance().createClip();
	});
	connect(marker_, &QPushButton::clicked, this, [] { BluFoxApi::instance().addMarker(); });
	clipRow_->hide();
	middle->addWidget(clipRow_);

	// While live: OBS's scenes as buttons (the same as a click in OBS's list).
	liveScenesLabel_ = makeLabel(T("Rail.Scenes"), "sectionLabel", host);
	liveScenesLabel_->hide();
	middle->addWidget(liveScenesLabel_);
	liveScenes_ = new QWidget(host);
	liveScenes_->setAccessibleName(T("Rail.Scenes"));
	liveScenesGrid_ = new QGridLayout(liveScenes_);
	liveScenesGrid_->setContentsMargins(0, 0, 0, 0);
	liveScenesGrid_->setSpacing(6);
	liveScenes_->installEventFilter(this);
	liveScenes_->hide();
	middle->addWidget(liveScenes_);

	// While live: the last thing that happened on the channel.
	eventLine_ = new QFrame(host);
	eventLine_->setObjectName(QStringLiteral("eventLine"));
	auto *el = new QHBoxLayout(eventLine_);
	el->setContentsMargins(12, 9, 12, 9);
	el->setSpacing(8);
	eventIcon_ = new QLabel(eventLine_);
	eventIcon_->setFixedSize(16, 16);
	eventText_ = makeLabel(QString(), "eventText", eventLine_, true);
	eventText_->setTextFormat(Qt::RichText);
	eventTime_ = makeLabel(QString(), "eventTime", eventLine_);
	el->addWidget(eventIcon_, 0, Qt::AlignVCenter);
	el->addWidget(eventText_, 1);
	el->addWidget(eventTime_, 0, Qt::AlignVCenter);
	eventLine_->hide();
	middle->addWidget(eventLine_);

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
	liveExtras_->hide();
	middle->addWidget(liveExtras_);
	column->addWidget(flow_);
	// Room left over goes below everything, never between the parts.
	column->addStretch(1);
	layout->addWidget(scroll_, 1);

	// The one main button, always in view: Go live (or Add a platform), and
	// End stream while live.
	bar_ = new QFrame(page);
	bar_->setObjectName(QStringLiteral("pinnedBar"));
	auto *bl = new QVBoxLayout(bar_);
	bl->setContentsMargins(12, 12, 12, 14);
	bl->setSpacing(8);
	goLive_ = makeButton(T("Dock.GoLive"), "primary", 48, bar_, QStringLiteral("radio"));
	goLive_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(goLive_, T("Dock.GoLive"), T("Dock.GoLive.Tip"));
	connect(goLive_, &QPushButton::clicked, this, &BluFoxDock::goLive);
	bl->addWidget(goLive_);
	addPlatform_ = makeButton(T("Dock.AddPlatform"), "primary", 48, bar_);
	addPlatform_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(addPlatform_, &QPushButton::clicked, this, [this] { openWizard(1); });
	bl->addWidget(addPlatform_);
	railHint_ = makeLabel(T("Home.FoldsHint"), "hint", bar_, true);
	railHint_->setAlignment(Qt::AlignCenter);
	bl->addWidget(railHint_);
	end_ = makeButton(T("Dock.End"), "end", 48, bar_);
	end_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(end_, T("Dock.End"), T("Dock.End.Tip"));
	connect(end_, &QPushButton::clicked, this, &BluFoxDock::askEndStream);
	end_->hide();
	bl->addWidget(end_);
	layout->addWidget(bar_);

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

QWidget *BluFoxDock::buildScenesPage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	auto *scroll = new QScrollArea(page);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll);
	content->setObjectName(QStringLiteral("scrollContent"));
	scroll->setWidget(content);
	auto *col = new QVBoxLayout(content);
	col->setContentsMargins(12, 14, 12, 14);
	col->setSpacing(10);

	auto *head = new QHBoxLayout();
	head->setSpacing(8);
	auto *title = makeLabel(T("Rail.Scenes"), "pageTitle", content);
	head->addWidget(title, 1);
	scenesNote_ = makeLabel(T("Scenes.Page.Same"), "pageNote", content);
	head->addWidget(scenesNote_, 0, Qt::AlignVCenter);
	col->addLayout(head);

	// Nothing to list (yet): what is going on, and the way forward.
	scenesCard_ = new QFrame(content);
	scenesCard_->setObjectName(QStringLiteral("card"));
	auto *sc = new QVBoxLayout(scenesCard_);
	sc->setContentsMargins(16, 16, 16, 16);
	sc->setSpacing(8);
	scenesCardTitle_ = makeLabel(QString(), "emptyTitle", scenesCard_, true);
	scenesCardText_ = makeLabel(QString(), "emptyText", scenesCard_, true);
	scenesBuild_ = makeButton(T("Menu.BuildScenes"), "secondary", 40, scenesCard_, QStringLiteral("layers"));
	connect(scenesBuild_, &QPushButton::clicked, this, [this] { SceneBuilderDialog::showBuilder(window()); });
	sc->addWidget(scenesCardTitle_);
	sc->addWidget(scenesCardText_);
	sc->addWidget(scenesBuild_, 0, Qt::AlignLeft);
	scenesCard_->hide();
	col->addWidget(scenesCard_);

	sceneRowsLayout_ = new QVBoxLayout();
	sceneRowsLayout_->setSpacing(8);
	col->addLayout(sceneRowsLayout_);
	col->addStretch(1);
	layout->addWidget(scroll, 1);

	scenesBar_ = new QFrame(page);
	scenesBar_->setObjectName(QStringLiteral("pinnedBar"));
	auto *bl = new QVBoxLayout(scenesBar_);
	bl->setContentsMargins(12, 12, 12, 14);
	bl->setSpacing(8);
	scenesUpdate_ = makeButton(QString(), "primary", 44, scenesBar_, QStringLiteral("send"));
	scenesUpdate_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(scenesUpdate_, &QPushButton::clicked, this, [this] {
		SceneSync::instance().applyLayout();
		scenesDirty_ = true;
		flash(T("Scenes.New.Applied"));
		refresh();
	});
	bl->addWidget(scenesUpdate_);
	scenesNotNow_ = makeButton(T("Common.NotNow"), "quiet", 36, scenesBar_);
	scenesNotNow_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(scenesNotNow_, &QPushButton::clicked, this, [] { SceneSync::instance().dismissLayout(); });
	bl->addWidget(scenesNotNow_);
	scenesWait_ = makeLabel(T("Scenes.Page.WaitLive"), "hint", scenesBar_, true);
	scenesWait_->setAlignment(Qt::AlignCenter);
	bl->addWidget(scenesWait_);
	scenesKeep_ = makeLabel(T("Scenes.Page.Keeps"), "hint", scenesBar_, true);
	scenesKeep_->setAlignment(Qt::AlignCenter);
	bl->addWidget(scenesKeep_);
	layout->addWidget(scenesBar_);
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
	placeRail();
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
		scrim_->setGeometry(homePage_->rect().adjusted(0, bandBottom(), 0, 0));
		const int h = sheet_->sizeHint().height();
		sheet_->setGeometry(12, qMax(bandBottom() + 12, (homePage_->height() - h) / 2), homePage_->width() - 24,
				    h);
	}
	// The channel's name leaves the header before the fox and "LIVE" would.
	headerName_->setVisible(headerAvatar_->isVisibleTo(header_) && width() >= 340);
}

bool BluFoxDock::eventFilter(QObject *watched, QEvent *event)
{
	// The sidebar opened over the page closes on a click into the page.
	if (railPeek_ && event->type() == QEvent::MouseButtonPress && watched->isWidgetType() &&
	    pages_->isAncestorOf(static_cast<QWidget *>(watched))) {
		railPeek_ = false;
		applyRail(true);
	}
	if (watched == body_ && event->type() == QEvent::Resize)
		placeRail();
	if (event->type() == QEvent::Resize && (watched == liveScenes_ || watched->property("scene").isValid()))
		QTimer::singleShot(0, this, &BluFoxDock::fitLiveScenes);
	return QWidget::eventFilter(watched, event);
}

int BluFoxDock::bandBottom() const
{
	// The band scrolls with the column: where its bottom is now, at least 0.
	if (band_->isHidden())
		return 0;
	return qMax(0, band_->mapTo(homePage_, QPoint(0, band_->height())).y());
}

void BluFoxDock::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && sheet_->isVisible()) {
		closeSheet(); // Escape keeps streaming
		return;
	}
	if (event->key() == Qt::Key_Escape && railPeek_) {
		railPeek_ = false;
		applyRail(true);
		return;
	}
	QWidget::keyPressEvent(event);
}

// --- sidebar and pages ------------------------------------------------------

bool BluFoxDock::narrowRail() const
{
	// Next to the open sidebar the page would be too narrow. With the chat
	// beside it, the page keeps its own width.
	return !wide_ && width() - NavRail::kOpen < kMinPage;
}

void BluFoxDock::applyRail(bool animate)
{
	// Before the stream the sidebar keeps the choice made then, while live
	// the one made while live (folded unless opened there).
	const Config &cfg = Config::instance();
	const bool wanted = live_ ? cfg.dockRailOpenLive : cfg.dockRailOpen;
	rail_->setOpen(narrow_ ? railPeek_ : wanted, animate);
	// While it lies over the page, a click into the page closes it.
	if (railPeek_)
		qApp->installEventFilter(this);
	else
		qApp->removeEventFilter(this);
	railHint_->setVisible(!live_ && rail_->isOpen() && !narrow_ && !cfg.dockRailOpenLive && !goLive_->isHidden());
	placeRail();
}

void BluFoxDock::placeRail()
{
	const int w = rail_->currentWidth();
	railSpace_->setFixedWidth(narrow_ ? NavRail::kSlim : w);
	rail_->setGeometry(0, 0, w, body_->height());
	rail_->raise();
}

void BluFoxDock::foldClicked()
{
	if (narrow_) {
		// Too narrow to keep it open: it opens over the page for now.
		railPeek_ = !rail_->isOpen();
	} else {
		Config &cfg = Config::instance();
		bool &wanted = live_ ? cfg.dockRailOpenLive : cfg.dockRailOpen;
		wanted = !rail_->isOpen();
		cfg.save();
	}
	applyRail(true);
}

void BluFoxDock::showPage(Page page)
{
	if (page == Page::Chat && (chatDocked_ || wide_))
		page = Page::Home;
	if (page == Page::Scenes && !SceneBuilderDialog::available())
		page = Page::Home;
	const bool fresh = page != page_;
	page_ = page;
	rail_->setCurrent(page == Page::Scenes
				  ? QStringLiteral("scenes")
				  : (page == Page::Chat ? QStringLiteral("chat") : QStringLiteral("home")));
	pages_->setCurrentWidget(page == Page::Scenes ? scenesPage_ : (page == Page::Chat ? chat_ : homePage_));
	if (page == Page::Chat)
		chat_->markRead();
	emit chat_->unreadChanged(chat_->unread());
	if (page == Page::Scenes && fresh) {
		// The Studio's layout as it is now, and OBS's scenes as they are now.
		scenesDirty_ = true;
		SceneSync &sync = SceneSync::instance();
		if (sync.scenesBuilt() && BluFoxApi::instance().liveAvailable())
			sync.fetch();
		refresh();
	}
	updateChatPolling();
}

void BluFoxDock::setChatDocked(bool docked)
{
	chatDocked_ = docked;
	if (docked && page_ == Page::Chat)
		showPage(Page::Home);
	refreshLayout();
	updateChatPolling();
}

void BluFoxDock::scenesChanged()
{
	scenesDirty_ = true;
	refresh();
}

void BluFoxDock::refreshLayout()
{
	// From 760 px the chat moves into a column of its own next to the pages.
	const bool wide = width() >= kWideFrom && !chatDocked_;
	if (wide != wide_) {
		wide_ = wide;
		chat_->setMode(wide ? ChatPanel::Mode::Column : ChatPanel::Mode::Tab);
		if (wide) {
			if (page_ == Page::Chat)
				showPage(Page::Home);
			pages_->removeWidget(chat_);
			bodyRow_->addWidget(chat_, 1);
			pages_->setFixedWidth(kHomeColumn);
			pages_->setObjectName(QStringLiteral("wideColumn"));
			chat_->show();
		} else {
			bodyRow_->removeWidget(chat_);
			pages_->addWidget(chat_);
			pages_->setMinimumWidth(0);
			pages_->setMaximumWidth(QWIDGETSIZE_MAX);
			pages_->setObjectName(QString());
		}
		repolish(pages_);
	}
	if (chatDocked_ && bodyRow_->indexOf(chat_) >= 0)
		chat_->hide();
	else if (wide_)
		chat_->show();
	rail_->setItemVisible(QStringLiteral("chat"), !wide_ && !chatDocked_);
	const bool narrow = narrowRail();
	if (narrow != narrow_) {
		narrow_ = narrow;
		railPeek_ = false;
		applyRail(false);
		// The health lines are shorter in a narrow dock.
		refresh();
	}
	emit chat_->unreadChanged(chat_->unread());
	placeRail();
}

void BluFoxDock::updateChatPolling()
{
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	// The separate chat dock counts as shown while it is open.
	const bool chatShown = chatDocked_ || (dockVisible_ && (wide_ || page_ == Page::Chat));
	// While live the list also fills behind the other pages, for the count on
	// Chat. Before the stream, BluFox is asked for chat only while it is shown.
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
	headerFox_->setPixmap(foxMark(20, dpr));
	brand_->setText(QStringLiteral("BluFox <span style=\"color:%1\">Live</span>").arg(c.emberText.name()));
	rail_->applyTheme(c);
	clip_->setIcon(lineIconSet(QStringLiteral("clip"), c.text));
	marker_->setIcon(lineIconSet(QStringLiteral("marker"), c.text));
	clip_->setIconSize(QSize(16, 16));
	marker_->setIconSize(QSize(16, 16));
	goLive_->setIcon(lineIconSet(QStringLiteral("radio"), c.onEmber));
	goLive_->setIconSize(QSize(18, 18));
	scenesUpdate_->setIcon(lineIconSet(QStringLiteral("send"), c.onEmber));
	scenesUpdate_->setIconSize(QSize(16, 16));
	scenesBuild_->setIcon(lineIconSet(QStringLiteral("layers"), c.text));
	eventIcon_->setPixmap(lineIcon(QStringLiteral("radio"), c.emberText, 16, dpr));
	detailsToggle_->setColors(c.text2, c.text3, c.focus);
	chat_->applyTheme(c);
	for (auto &entry : rows_) {
		if (entry.second.toggle)
			entry.second.toggle->setColors(c.ember, c.dark ? QColor(0x4a, 0x4f, 0x5e) : c.buttonBorder,
						       c.focus);
	}
	scenesDirty_ = true;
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

// --- refresh ----------------------------------------------------------------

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
		// Going live (or ending) shows Home; the sidebar folds or opens
		// again as chosen for that state.
		railPeek_ = false;
		showPage(Page::Home);
		applyRail(true);
	}
	readScenes();
	refreshHeader(live);
	refreshBand(statuses, live);
	// The notice first: the Twitch note also names the qualities in the rows.
	refreshNotice(statuses, live);
	refreshChecks(live);
	refreshRows(statuses, live);
	refreshActions(statuses, live);
	refreshLiveScenes(live);
	refreshEvent();
	refreshDetails(statuses);
	refreshScenesPage(live);
}

void BluFoxDock::readScenes()
{
	if (!scenesDirty_)
		return;
	if (!OutputManager::instance().frontendReady()) {
		// OBS is still loading: its scenes can't be asked for yet.
		scenesKnown_ = false;
		scenes_ = ApplyReport();
		liveSceneNames_.clear();
		return;
	}
	scenesDirty_ = false;
	// A dry run: what applying the Studio's layout would change, per scene.
	SceneSync &sync = SceneSync::instance();
	scenesKnown_ = SceneBuilderDialog::available() && sync.hasLayout() && sync.scenesOpen();
	scenes_ = scenesKnown_ ? blufox::applyLayout(sync.layout(), true) : ApplyReport();
	liveSceneNames_ = obsSceneNames(&currentScene_);
}

void BluFoxDock::refreshHeader(bool live)
{
	livePill_->setVisible(live);
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &summary = api.summary();
	const bool named = api.isSignedIn() && summary.valid && !summary.displayName.isEmpty();
	if (named) {
		headerAvatar_->setPixmap(avatarPixmap(api.avatar(), summary.displayName, 22, devicePixelRatioF()));
		headerName_->setText(summary.displayName);
		headerName_->setToolTip(summary.displayName);
		header_->setAccessibleDescription(summary.displayName);
	}
	headerAvatar_->setVisible(named);
	headerName_->setVisible(named && width() >= 340);
}

void BluFoxDock::refreshBand(const QVector<OutputStatus> &statuses, bool live)
{
	band_->setVisible(live);
	if (!live) {
		clock_.stop();
		return;
	}
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &summary = api.summary();
	const bool signedIn = api.isSignedIn();

	int starting = 0, liveCount = 0, total = 0;
	for (const OutputStatus &s : statuses) {
		if (s.state == OutputState::Starting)
			++starting;
		if (s.state == OutputState::Live)
			++liveCount;
		if (s.state != OutputState::Off)
			++total;
	}

	const bool named = signedIn && summary.valid && !summary.displayName.isEmpty();
	bandTop_->setText(named ? T("Dock.LiveAs").arg(summary.displayName) : T("Dock.LivePill"));
	const bool onlyStarting = starting > 0 && liveCount == 0;
	QString sub;
	if (onlyStarting)
		sub = total == 1 ? T("Dock.StartingOne") : T("Dock.StartingMany").arg(total);
	else if (liveCount == total)
		sub = countText(liveCount, "Dock.LiveOne", "Dock.LiveMany");
	else
		sub = T("Dock.LiveSome").arg(liveCount).arg(total);
	if (!onlyStarting && signedIn && summary.valid && summary.viewers >= 0)
		sub += QStringLiteral(" · ") + T("Dock.Viewers").arg(formatNumber(summary.viewers));
	bandSub_->setText(sub);
	bandRight_->setText(onlyStarting ? T("Dock.GoingLive") : QString());
	bandRight_->setVisible(onlyStarting);
	const qint64 since = OutputManager::instance().liveSinceMs();
	bigState_->setText(QString::fromStdString(
		formatClock(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0)));
	if (!clock_.isActive())
		clock_.start();
	bandTop_->setToolTip(bandTop_->text());
	bigState_->setAccessibleDescription(bigState_->text() + QStringLiteral(". ") + bandSub_->text());
	band_->setAccessibleName(bigState_->text() + QStringLiteral(", ") + bandSub_->text());
}

void BluFoxDock::refreshChecks(bool live)
{
	homeTitle_->setVisible(!live);
	checks_->setVisible(!live);
	if (live)
		return;
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &summary = api.summary();
	const Config &cfg = Config::instance();
	SceneSync &sync = SceneSync::instance();

	// The website's scenes and OBS's: changes not in OBS yet, or all the same.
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
			QStringList names;
			for (const SceneReport &s : scenes_.perScene)
				names << s.name;
			scenesCheck_->set("ok",
					  countText(int(scenes_.perScene.size()), "Home.Match.One", "Home.Match.Many"),
					  names.join(QStringLiteral(", ")), colors_);
			scenesCheck_->setAction(QString(), "quiet", {});
			scenesShown = true;
		}
	}
	scenesCheck_->setVisible(scenesShown);

	// BluFox: chat, clips and markers (streaming works without it).
	if (!api.isSignedIn()) {
		connectCheck_->set("opt", T("Dock.Connect"), T("Dock.Connect.Sub"), colors_);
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
				if (s.droppedFrames > 0 || !narrow_)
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
	if ((live && goLive_->hasFocus()) || (!live && end_->hasFocus()))
		setFocus(Qt::OtherFocusReason);
	goLive_->setVisible(!live && ready > 0);
	addPlatform_->setVisible(!live && noPlatforms);
	end_->setVisible(live);
	bar_->setVisible(!goLive_->isHidden() || !addPlatform_->isHidden() || live);
	railHint_->setVisible(!live && rail_->isOpen() && !narrow_ && !cfg.dockRailOpenLive && !goLive_->isHidden());
	list_->setVisible(!noPlatforms || live);
	streamTo_->setVisible(!live && !list_->isHidden());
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

	liveExtras_->setVisible(live);
	// Clip and Marker stay hidden until they can work.
	clip_->setVisible(live && signedIn && summary.valid && summary.canClip);
	marker_->setVisible(live && signedIn && summary.valid && summary.canMarker);
	clipRow_->setVisible(!clip_->isHidden() || !marker_->isHidden());
	if (live) {
		QStringList names;
		for (const OutputStatus &s : statuses)
			if (s.state != OutputState::Off)
				names << (s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name);
		end_->setAccessibleDescription(names.isEmpty() ? QString() : T("Dock.End.Desc").arg(joinNames(names)));
	}
}

void BluFoxDock::refreshLiveScenes(bool live)
{
	const QStringList names = liveSceneNames_.mid(0, kMaxSceneButtons);
	const bool show = live && names.size() > 1;
	liveScenesLabel_->setVisible(show);
	liveScenes_->setVisible(show);
	if (!show)
		return;
	bool same = int(sceneButtons_.size()) == names.size();
	for (size_t i = 0; same && i < sceneButtons_.size(); ++i)
		same = sceneButtons_[i]->property("scene").toString() == names[int(i)];
	if (!same) {
		const bool hadFocus = liveScenes_->isAncestorOf(focusWidget());
		for (QPushButton *b : sceneButtons_)
			b->deleteLater();
		sceneButtons_.clear();
		for (const QString &name : names) {
			auto *b = makeButton(name, "secondary", 36, liveScenes_);
			b->setProperty("scene", name);
			b->setProperty("compact", true);
			b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			b->installEventFilter(this);
			describe(b, name, T("Dock.Scene.Tip").arg(name));
			connect(b, &QPushButton::clicked, this, [name] {
				obs_source_t *scene = obs_get_source_by_name(name.toUtf8().constData());
				if (!scene)
					return;
				obs_frontend_set_current_scene(scene);
				obs_source_release(scene);
			});
			sceneButtons_.push_back(b);
		}
		if (hadFocus)
			setFocus(Qt::OtherFocusReason);
	}
	// Three side by side, two where three would cut the names short.
	const int columns = liveScenes_->width() >= 340 ? 3 : 2;
	for (size_t i = 0; i < sceneButtons_.size(); ++i) {
		QPushButton *b = sceneButtons_[i];
		const int at = liveScenesGrid_->indexOf(b);
		int row = -1, col = -1, rs = 0, cs = 0;
		if (at >= 0)
			liveScenesGrid_->getItemPosition(at, &row, &col, &rs, &cs);
		if (row != int(i) / columns || col != int(i) % columns) {
			liveScenesGrid_->removeWidget(b);
			liveScenesGrid_->addWidget(b, int(i) / columns, int(i) % columns);
		}
		const bool current = b->property("scene").toString() == currentScene_;
		if (b->property("current").toBool() != current) {
			b->setProperty("current", current);
			repolish(b);
		}
		b->setAccessibleDescription(current ? T("Dock.Scene.Current") : QString());
	}
	for (int c = 0; c < 3; ++c)
		liveScenesGrid_->setColumnStretch(c, c < columns ? 1 : 0);
	QTimer::singleShot(0, this, &BluFoxDock::fitLiveScenes);
}

void BluFoxDock::fitLiveScenes()
{
	// Long scene names are cut with an ellipsis; the full name is the tooltip.
	for (QPushButton *b : sceneButtons_) {
		const QString name = b->property("scene").toString();
		// The button's side padding (8 px each) and its border.
		const int room = qMax(24, b->width() - 20);
		const QString text = b->fontMetrics().elidedText(name, Qt::ElideRight, room);
		if (b->text() != text)
			b->setText(text);
	}
	if (live_ && !sceneButtons_.empty() && liveScenes_->isVisible()) {
		const int columns = liveScenes_->width() >= 340 ? 3 : 2;
		int row = -1, col = -1, rs = 0, cs = 0;
		const int at = liveScenesGrid_->indexOf(sceneButtons_.back());
		if (at >= 0)
			liveScenesGrid_->getItemPosition(at, &row, &col, &rs, &cs);
		const int last = int(sceneButtons_.size()) - 1;
		if (row != last / columns || col != last % columns)
			refreshLiveScenes(true);
	}
}

void BluFoxDock::refreshEvent()
{
	// The last raid BluFox knows of, while it belongs to this stream.
	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	const qint64 since = OutputManager::instance().liveSinceMs();
	const bool show = live_ && api.isSignedIn() && s.valid && s.lastRaid.has_value() &&
			  (since <= 0 || !s.lastRaid->at.isValid() || s.lastRaid->at.toMSecsSinceEpoch() >= since);
	eventLine_->setVisible(show);
	if (!show)
		return;
	const RaidInfo &raid = *s.lastRaid;
	const QString viewers = formatNumber(raid.viewers);
	const QString plain = raid.from.isEmpty() ? T("Dock.Event.RaidAnon").arg(viewers)
						  : T("Dock.Event.Raid").arg(raid.from, viewers);
	eventText_->setText(
		raid.from.isEmpty()
			? plain.toHtmlEscaped()
			: T("Dock.Event.Raid")
				  .toHtmlEscaped()
				  .arg(QStringLiteral("<b>%1</b>").arg(raid.from.toHtmlEscaped()), viewers));
	QString when;
	if (raid.at.isValid()) {
		const qint64 secs = qMax<qint64>(0, raid.at.secsTo(QDateTime::currentDateTimeUtc()));
		when = secs < 60 ? T("Dock.Event.Now")
				 : (secs < 3600 ? T("Dock.Event.Minutes").arg(secs / 60)
						: T("Dock.Event.Hours").arg(secs / 3600));
	}
	eventTime_->setText(when);
	eventTime_->setVisible(!when.isEmpty());
	eventLine_->setAccessibleName(plain + (when.isEmpty() ? QString() : QStringLiteral(", ") + when));
}

void BluFoxDock::refreshScenesPage(bool live)
{
	const bool available = SceneBuilderDialog::available();
	rail_->setItemVisible(QStringLiteral("scenes"), available);
	if (!available) {
		if (page_ == Page::Scenes)
			showPage(Page::Home);
		return;
	}
	SceneSync &sync = SceneSync::instance();
	QString cardTitle, cardText;
	bool build = false;
	if (!sync.scenesBuilt()) {
		cardTitle = T("Scenes.Page.None.Title");
		cardText = T("Scenes.Page.None.Text");
		build = true;
	} else if (OutputManager::instance().frontendReady() && !sync.scenesOpen()) {
		cardTitle = T("Scenes.Page.Elsewhere.Title");
		cardText = T("Scenes.Page.Elsewhere.Text").arg(Config::instance().scenesCollection);
	} else if (!scenesKnown_) {
		cardTitle = sync.lastError() == LayoutError::None ? T("Scenes.Page.Checking")
								  : T("Scenes.Page.Unreachable.Title");
		cardText = sync.lastError() == LayoutError::None ? QString() : T("Scenes.Page.Unreachable.Text");
	}
	scenesCard_->setVisible(!cardTitle.isEmpty());
	scenesCardTitle_->setText(cardTitle);
	scenesCardText_->setText(cardText);
	scenesCardText_->setVisible(!cardText.isEmpty());
	scenesBuild_->setVisible(build);

	// The Studio's scenes as OBS has them, each with what is still different.
	const bool offered = scenesKnown_ && sync.layoutOffered();
	const QVector<SceneReport> &list = scenesKnown_ ? scenes_.perScene : QVector<SceneReport>();
	while (int(sceneRows_.size()) > list.size()) {
		sceneRows_.back()->deleteLater();
		sceneRows_.pop_back();
	}
	while (int(sceneRows_.size()) < list.size()) {
		auto *row = new SceneRow(scenesPage_);
		sceneRowsLayout_->addWidget(row);
		sceneRows_.push_back(row);
	}
	const qreal dpr = devicePixelRatioF();
	int changed = 0;
	for (int i = 0; i < list.size(); ++i) {
		const SceneReport &s = list[i];
		const bool changes = offered && s.changes > 0;
		if (changes)
			++changed;
		PlanInput in;
		in.templates = {s.tpl};
		in.camera = true;
		in.overlays = planOverlays(sync.layout());
		const PlanResult plan = planScenes(in);
		const QPixmap thumb = plan.scenes.empty() ? QPixmap() : scenePixmap(plan.scenes.front(), 96, dpr);
		const QString sub = s.overlays == 0
					    ? T("Scenes.Row.NoOverlays")
					    : countText(s.overlays, "Scenes.Row.OneOverlay", "Scenes.Row.Overlays");
		sceneRows_[size_t(i)]->set(s.name, sub,
					   changes ? countText(s.changes, "Scenes.Row.OneChange", "Scenes.Row.Changes")
						   : T("Scenes.Row.Same"),
					   changes ? "warn" : "ok", thumb);
	}
	scenesNote_->setVisible(!list.isEmpty());

	scenesUpdate_->setText(countText(qMax(1, changed), "Scenes.Page.UpdateOne", "Scenes.Page.UpdateMany"));
	scenesUpdate_->setAccessibleName(scenesUpdate_->text());
	// Applying changes the scenes on stream: it waits until the stream ends.
	scenesUpdate_->setVisible(offered && !live);
	scenesNotNow_->setVisible(offered && !live);
	scenesWait_->setVisible(offered && live);
	scenesKeep_->setVisible(!list.isEmpty());
	scenesBar_->setVisible(!list.isEmpty());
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
	scrim_->setGeometry(homePage_->rect().adjusted(0, bandBottom(), 0, 0));
	scrim_->show();
	scrim_->raise();
	const int w = homePage_->width() - 24;
	sheet_->setFixedWidth(w);
	const int h = sheet_->sizeHint().height();
	sheet_->setGeometry(12, qMax(bandBottom() + 12, (homePage_->height() - h) / 2), w, h);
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
