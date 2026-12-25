// SPDX-License-Identifier: GPL-2.0-or-later
// The Scenes tab (P5-Scenes): Direct or Studio Mode, Preview and On air side
// by side, Switch with the transition, every scene as a picture, the overlays
// of the scene on air with a switch each, and the Studio's layout updates.
#include "dock.hpp"
#include "dock_internal.hpp"
#include "i18n.hpp"
#include "scene_builder.hpp"
#include "scene_thumb.hpp"
#include "widgets.hpp"

#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../scenes/obs_control.hpp"
#include "../scenes/scene_snapshots.hpp"
#include "../scenes/scene_sync.hpp"

#include <obs-frontend-api.h>

namespace blufox {

using namespace dock;

namespace {

// Pictures are rendered at twice the tile size, at most this wide.
constexpr int kSnapshotWidth = 352;

} // namespace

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
	col->setContentsMargins(14, 14, 14, 14);
	col->setSpacing(14);

	studioSwitch_ = new Segmented(content);
	studioSwitch_->setItems({QStringLiteral("direct"), QStringLiteral("studio")},
				{T("Scenes.Direct"), T("Scenes.StudioMode")});
	studioSwitch_->setAccessibleName(T("Scenes.StudioMode"));
	connect(studioSwitch_, &Segmented::chosen, this, [this](const QString &id) {
		obsctl::setStudioMode(id == QLatin1String("studio"));
		scenesDirty_ = true;
		refresh();
	});
	col->addWidget(studioSwitch_);

	// Studio Mode: what is next (blue) and what is on air (coral).
	studioBox_ = new QWidget(content);
	auto *sb = new QVBoxLayout(studioBox_);
	sb->setContentsMargins(0, 0, 0, 0);
	sb->setSpacing(10);
	auto *pair = new QGridLayout();
	pair->setHorizontalSpacing(8);
	pair->setVerticalSpacing(5);
	previewLabel_ = makeLabel(T("Scenes.Preview"), "previewLabel", studioBox_);
	programLabel_ = makeLabel(T("Scenes.OnAir"), "programLabel", studioBox_);
	previewTile_ = new SceneTile(studioBox_);
	programTile_ = new SceneTile(studioBox_);
	previewTile_->setShowName(false);
	programTile_->setShowName(false);
	pair->addWidget(previewLabel_, 0, 0);
	pair->addWidget(programLabel_, 0, 1);
	pair->addWidget(previewTile_, 1, 0);
	pair->addWidget(programTile_, 1, 1);
	sb->addLayout(pair);
	switchRow_ = new QHBoxLayout();
	switchRow_->setSpacing(8);
	switch_ = makeButton(T("Scenes.Switch"), "primary", 44, studioBox_, QStringLiteral("redo"));
	switch_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	describe(switch_, T("Scenes.Switch"), T("Scenes.Switch.Tip"));
	connect(switch_, &QPushButton::clicked, this, [] { obsctl::transitionToProgram(); });
	switchRow_->addWidget(switch_, 1);
	sb->addLayout(switchRow_);
	col->addWidget(studioBox_);

	// The transition, with its length (none for Cut or a stinger). Next to
	// Switch in Studio Mode, on its own line in Direct mode.
	transBox_ = new QWidget(content);
	auto *transRow = new QHBoxLayout(transBox_);
	transRow->setContentsMargins(0, 0, 0, 0);
	transRow->setSpacing(8);
	transition_ = new QComboBox(transBox_);
	transition_->setObjectName(QStringLiteral("dockCombo"));
	transition_->setAccessibleName(T("Scenes.Transition"));
	transition_->setToolTip(T("Scenes.Transition"));
	transition_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	transition_->setMinimumContentsLength(8);
	connect(transition_, &QComboBox::activated, this, [this](int i) {
		obsctl::setTransition(transition_->itemData(i).toString());
		refreshTransitions();
	});
	transitionLength_ = new QDoubleSpinBox(transBox_);
	transitionLength_->setObjectName(QStringLiteral("dockSpin"));
	transitionLength_->setRange(0.05, 20.0);
	transitionLength_->setSingleStep(0.1);
	transitionLength_->setDecimals(2);
	transitionLength_->setSuffix(QStringLiteral(" s"));
	transitionLength_->setAccessibleName(T("Scenes.TransitionLength"));
	transitionLength_->setToolTip(T("Scenes.TransitionLength"));
	connect(transitionLength_, &QDoubleSpinBox::editingFinished, this, [this] {
		obsctl::setTransitionMs(int(transitionLength_->value() * 1000.0 + 0.5));
		refreshTransitions();
	});
	transRow->addWidget(transition_, 1);
	transRow->addWidget(transitionLength_);
	directTrans_ = new QWidget(content);
	auto *dt = new QHBoxLayout(directTrans_);
	dt->setContentsMargins(0, 0, 0, 0);
	dt->addWidget(transBox_);
	col->addWidget(directTrans_);

	allScenesHead_ = new SectionHead(T("Scenes.All"), content);
	if (SceneBuilderDialog::available())
		allScenesHead_->setLink(T("Scenes.EditInStudio"));
	connect(allScenesHead_, &SectionHead::linkClicked, this, [] { openHttpsLink(BluFoxApi::dashboardUrl()); });
	col->addWidget(allScenesHead_);
	allScenes_ = new QWidget(content);
	allScenes_->setAccessibleName(T("Scenes.All"));
	allScenesGrid_ = new QGridLayout(allScenes_);
	allScenesGrid_->setContentsMargins(0, 0, 0, 0);
	allScenesGrid_->setHorizontalSpacing(10);
	allScenesGrid_->setVerticalSpacing(12);
	col->addWidget(allScenes_);

	overlaysHead_ = new SectionHead(QString(), content);
	col->addWidget(overlaysHead_);
	overlaysCard_ = makeCard(content, &overlaysLayout_, 12, 2);
	col->addWidget(overlaysCard_);

	// The Studio's layout: what is different in OBS, and the way to update.
	syncHead_ = new SectionHead(T("Scenes.FromStudio"), content);
	col->addWidget(syncHead_);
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
	syncButtons_ = new QWidget(content);
	auto *bl = new QVBoxLayout(syncButtons_);
	bl->setContentsMargins(0, 0, 0, 0);
	bl->setSpacing(6);
	scenesUpdate_ = makeButton(QString(), "primary", 44, syncButtons_, QStringLiteral("send"));
	scenesUpdate_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(scenesUpdate_, &QPushButton::clicked, this, [this] {
		SceneSync::instance().applyLayout();
		scenesDirty_ = true;
		flash(T("Scenes.New.Applied"));
		refresh();
	});
	bl->addWidget(scenesUpdate_);
	scenesNotNow_ = makeButton(T("Common.NotNow"), "quiet", 36, syncButtons_);
	scenesNotNow_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(scenesNotNow_, &QPushButton::clicked, this, [] { SceneSync::instance().dismissLayout(); });
	bl->addWidget(scenesNotNow_);
	scenesWait_ = makeLabel(T("Scenes.Page.WaitLive"), "hint", syncButtons_, true);
	scenesWait_->setAlignment(Qt::AlignCenter);
	bl->addWidget(scenesWait_);
	col->addWidget(syncButtons_);
	col->addStretch(1);
	layout->addWidget(scroll, 1);
	return page;
}

void BluFoxDock::readScenes()
{
	if (!scenesDirty_)
		return;
	if (!OutputManager::instance().frontendReady()) {
		// OBS is still loading: its scenes can't be asked for yet.
		scenesKnown_ = false;
		scenes_ = ApplyReport();
		sceneNames_.clear();
		return;
	}
	scenesDirty_ = false;
	// A dry run: what applying the Studio's layout would change, per scene.
	SceneSync &sync = SceneSync::instance();
	scenesKnown_ = SceneBuilderDialog::available() && sync.hasLayout() && sync.scenesOpen();
	scenes_ = scenesKnown_ ? blufox::applyLayout(sync.layout(), true) : ApplyReport();
	sceneNames_ = obsctl::sceneNames();
	programScene_ = obsctl::programScene();
	previewScene_ = obsctl::previewScene();
}

void BluFoxDock::sceneClicked(const QString &name, bool fromScenesTab)
{
	// In Studio Mode a scene from the Scenes tab goes to the preview first;
	// everywhere else (and in Direct mode) it goes on air, as in OBS's list.
	if (fromScenesTab && obsctl::studioMode())
		obsctl::setPreviewScene(name);
	else
		obsctl::setProgramScene(name);
	scenesDirty_ = true;
	refresh();
}

void BluFoxDock::refreshScenesTab()
{
	if (!OutputManager::instance().frontendReady())
		return;
	const bool studio = obsctl::studioMode();
	studioSwitch_->setCurrent(studio ? QStringLiteral("studio") : QStringLiteral("direct"));
	studioBox_->setVisible(studio);
	// The transition goes next to Switch in Studio Mode, on its own line otherwise.
	auto *directRow = static_cast<QHBoxLayout *>(directTrans_->layout());
	if (studio && switchRow_->indexOf(transBox_) < 0) {
		directRow->removeWidget(transBox_);
		transBox_->setParent(studioBox_);
		switchRow_->addWidget(transBox_);
		transBox_->show();
	} else if (!studio && directRow->indexOf(transBox_) < 0) {
		switchRow_->removeWidget(transBox_);
		transBox_->setParent(directTrans_);
		directRow->addWidget(transBox_);
		transBox_->show();
	}
	directTrans_->setVisible(!studio);
	if (studio) {
		if (previewTile_->scene() != previewScene_)
			previewTile_->setImage(snapshots_.count(previewScene_) ? snapshots_[previewScene_] : QImage());
		if (programTile_->scene() != programScene_)
			programTile_->setImage(snapshots_.count(programScene_) ? snapshots_[programScene_] : QImage());
		previewTile_->setScene(previewScene_, 0);
		previewTile_->setState(false, true);
		programTile_->setScene(programScene_, 0);
		programTile_->setState(true, false);
		previewTile_->setToolTip(T("Scenes.PreviewIs").arg(previewScene_));
		programTile_->setToolTip(T("Scenes.OnAirIs").arg(programScene_));
		switch_->setEnabled(!previewScene_.isEmpty() && previewScene_ != programScene_);
	}
	refreshTransitions();

	// Every scene, three to a row.
	const int columns = 3;
	while (int(allTiles_.size()) > sceneNames_.size()) {
		allTiles_.back()->deleteLater();
		allTiles_.pop_back();
	}
	while (int(allTiles_.size()) < sceneNames_.size()) {
		auto *t = new SceneTile(allScenes_);
		t->setColors(colors_);
		connect(t, &SceneTile::clicked, this, [this, t] { sceneClicked(t->scene(), true); });
		const int i = int(allTiles_.size());
		allScenesGrid_->addWidget(t, i / columns, i % columns);
		allTiles_.push_back(t);
	}
	for (int c = 0; c < columns; ++c)
		allScenesGrid_->setColumnStretch(c, 1);
	for (int i = 0; i < sceneNames_.size(); ++i) {
		SceneTile *t = allTiles_[size_t(i)];
		if (t->scene() != sceneNames_[i])
			t->setImage(snapshots_.count(sceneNames_[i]) ? snapshots_[sceneNames_[i]] : QImage());
		t->setScene(sceneNames_[i], i + 1);
		t->setState(sceneNames_[i] == programScene_, studio && sceneNames_[i] == previewScene_);
	}
	allScenesHead_->setVisible(!sceneNames_.isEmpty());
	refreshOverlays();
	refreshStudioSync();
}

void BluFoxDock::refreshTransitions()
{
	const QVector<obsctl::TransitionInfo> list = obsctl::transitions();
	const QString current = obsctl::currentTransition();
	const int ms = obsctl::transitionMs();
	bool fixed = false;
	const QSignalBlocker block(transition_);
	transition_->clear();
	for (const obsctl::TransitionInfo &t : list) {
		const QString text = t.fixed ? t.name
					     : T("Scenes.TransitionWithLength").arg(t.name).arg(ms / 1000.0, 0, 'f', 1);
		transition_->addItem(text, t.name);
		if (t.name == current) {
			transition_->setCurrentIndex(transition_->count() - 1);
			fixed = t.fixed;
		}
	}
	transition_->setVisible(!list.isEmpty());
	transitionLength_->setVisible(!list.isEmpty() && !fixed);
	if (!transitionLength_->hasFocus()) {
		const QSignalBlocker b2(transitionLength_);
		transitionLength_->setValue(ms / 1000.0);
	}
}

void BluFoxDock::refreshOverlays()
{
	// The items of the scene on air, top first, each with a switch that
	// shows or hides it in OBS right away.
	const QVector<obsctl::SceneItemInfo> items = obsctl::sceneItems(programScene_);
	overlaysHead_->setText(T("Scenes.OverlaysIn").arg(programScene_));
	overlaysHead_->setVisible(!items.isEmpty());
	overlaysCard_->setVisible(!items.isEmpty());
	QStringList keyParts{programScene_, colors_.background.name()};
	for (const obsctl::SceneItemInfo &i : items)
		keyParts << QStringLiteral("%1:%2:%3:%4").arg(i.id).arg(i.name, i.icon).arg(i.visible);
	const QString key = keyParts.join(QChar(0x1f));
	if (key == overlaysKey_)
		return;
	const bool hadFocus = overlaysCard_->isAncestorOf(focusWidget());
	overlaysKey_ = key;
	clearLayout(overlaysLayout_);
	const QString scene = programScene_;
	for (int n = 0; n < items.size(); ++n) {
		const obsctl::SceneItemInfo &i = items[n];
		auto *row = new QFrame(overlaysCard_);
		row->setObjectName(QStringLiteral("overlayRow"));
		row->setProperty("first", n == 0);
		auto *rl = new QHBoxLayout(row);
		rl->setContentsMargins(0, 7, 0, 7);
		rl->setSpacing(10);
		auto *icon = new QLabel(row);
		icon->setFixedSize(15, 15);
		icon->setPixmap(lineIcon(i.icon, colors_.text2, 15, devicePixelRatioF()));
		rl->addWidget(icon);
		auto *name = makeLabel(i.name, "overlayName", row);
		name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		rl->addWidget(name, 1);
		auto *sw = new Switch(row);
		sw->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			      colors_.focus);
		sw->setChecked(i.visible);
		sw->setAccessibleName(T("Scenes.ShowItem").arg(i.name));
		sw->setToolTip(T("Scenes.ShowItem.Tip").arg(i.name, scene));
		const int64_t id = i.id;
		connect(sw, &Switch::clicked, this, [this, scene, id](bool on) {
			obsctl::setItemVisible(scene, id, on);
			overlaysKey_.clear();
			QTimer::singleShot(0, this, &BluFoxDock::refreshOverlays);
		});
		rl->addWidget(sw);
		overlaysLayout_->addWidget(row);
	}
	if (hadFocus)
		overlaysCard_->setFocus(Qt::OtherFocusReason);
}

void BluFoxDock::refreshStudioSync()
{
	const bool available = SceneBuilderDialog::available();
	syncHead_->setVisible(available);
	if (!available) {
		scenesCard_->hide();
		syncButtons_->hide();
		for (SceneRow *r : sceneRows_)
			r->hide();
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
		sceneRows_[size_t(i)]->show();
	}
	// Only the scenes with changes are worth a row here; all the same says so once.
	syncHead_->setVisible(!cardTitle.isEmpty() || !list.isEmpty());
	scenesUpdate_->setText(countText(qMax(1, changed), "Scenes.Page.UpdateOne", "Scenes.Page.UpdateMany"));
	scenesUpdate_->setAccessibleName(scenesUpdate_->text());
	// Applying changes the scenes on stream: it waits until the stream ends.
	scenesUpdate_->setVisible(offered && !live_);
	scenesNotNow_->setVisible(offered && !live_);
	scenesWait_->setVisible(offered && live_);
	syncButtons_->setVisible(offered);
}

void BluFoxDock::takeSnapshots()
{
	// Real pictures of the scenes, asked for only while their tiles are on
	// screen. OBS draws them between its own frames (scene_snapshots).
	if (!dockVisible_ || !OutputManager::instance().frontendReady() || size_ == Size::Slim)
		return;
	std::vector<SceneTile *> tiles;
	if (tab_ == Tab::Live && phase_ == Phase::During && openSheet_ == Sheet::None)
		tiles = liveTiles_;
	if (tab_ == Tab::Scenes) {
		tiles = allTiles_;
		if (obsctl::studioMode()) {
			tiles.push_back(previewTile_);
			tiles.push_back(programTile_);
		}
	}
	std::map<QString, int> wanted;
	for (SceneTile *t : tiles) {
		if (!t->isVisible() || t->scene().isEmpty())
			continue;
		const int w = qMin(kSnapshotWidth, qRound(t->width() * devicePixelRatioF()));
		int &best = wanted[t->scene()];
		best = qMax(best, w);
	}
	for (const auto &entry : wanted)
		SceneSnapshots::instance().request(entry.first, entry.second);
}

void BluFoxDock::snapshotReady(const QString &scene, const QImage &image)
{
	snapshots_[scene] = image;
	for (std::vector<SceneTile *> *list : {&liveTiles_, &allTiles_})
		for (SceneTile *t : *list)
			if (t->scene() == scene)
				t->setImage(image);
	for (SceneTile *t : {previewTile_, programTile_})
		if (t->scene() == scene)
			t->setImage(image);
}

} // namespace blufox
