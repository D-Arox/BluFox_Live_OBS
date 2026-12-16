// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_builder.hpp"
#include "i18n.hpp"
#include "scene_thumb.hpp"
#include "widgets.hpp"
#include "wizard.hpp"

#include "../core/scene_ownership.hpp"
#include "../multistream/config.hpp"
#include "../net/blufox_api.hpp"
#include "../scenes/scene_sync.hpp"

#include <obs-frontend-api.h>

#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QShowEvent>
#include <QAbstractItemView>
#include <QStyledItemDelegate>

#include <algorithm>

namespace blufox {

namespace {

constexpr int kWidth = 760;
constexpr int kTileThumb = 116;
constexpr const char *kCollectionName = "BluFox Live";
constexpr int kStepMinMs = 280; // each scene line stays readable

QPointer<SceneBuilderDialog> g_open;

// Two lines per entry in the Game list: the choice, then what it means.
class TwoLineDelegate : public QStyledItemDelegate {
public:
	explicit TwoLineDelegate(QObject *parent, const ThemeColors &c) : QStyledItemDelegate(parent), colors_(c) {}
	QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(200, 54); }
	void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
	{
		p->save();
		const bool selected = opt.state & QStyle::State_Selected;
		if (selected)
			p->fillRect(opt.rect,
				    QColor(colors_.ember.red(), colors_.ember.green(), colors_.ember.blue(), 41));
		const QRect r = opt.rect.adjusted(14, 7, -14, -7);
		QFont f = opt.font;
		f.setPixelSize(15);
		f.setBold(true);
		p->setFont(f);
		p->setPen(colors_.text);
		p->drawText(QRect(r.left(), r.top(), r.width(), r.height() / 2 + 2), Qt::AlignLeft | Qt::AlignVCenter,
			    p->fontMetrics().elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight,
							r.width()));
		f.setPixelSize(13);
		f.setBold(false);
		p->setFont(f);
		p->setPen(colors_.text2);
		p->drawText(QRect(r.left(), r.top() + r.height() / 2, r.width(), r.height() / 2),
			    Qt::AlignLeft | Qt::AlignVCenter,
			    p->fontMetrics().elidedText(index.data(Qt::UserRole + 1).toString(), Qt::ElideRight,
							r.width()));
		p->restore();
	}

private:
	ThemeColors colors_;
};

QPixmap tickBox(bool on, const ThemeColors &c, qreal dpr)
{
	QPixmap pm(QSize(18, 18) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	if (on) {
		p.setPen(Qt::NoPen);
		p.setBrush(c.ember);
		p.drawRoundedRect(QRectF(0, 0, 18, 18), 4, 4);
		p.drawPixmap(QRectF(2.5, 2.5, 13, 13), lineIcon(QStringLiteral("check"), c.onEmber, 13, dpr), QRectF());
	} else {
		p.setPen(QPen(c.buttonBorder, 2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(1, 1, 16, 16), 3, 3);
	}
	return pm;
}

QPixmap ringPixmap(const ThemeColors &c, qreal dpr)
{
	QPixmap pm(QSize(18, 18) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(QPen(c.line, 2));
	p.drawEllipse(QRectF(1, 1, 16, 16));
	return pm;
}

QString sceneTitle(SceneTemplate t)
{
	return T(QString::fromStdString(templateNameKey(t)));
}

} // namespace

bool SceneBuilderDialog::available()
{
	return BluFoxApi::instance().liveAvailable();
}

void SceneBuilderDialog::showBuilder(QWidget *parent)
{
	if (!available())
		return;
	if (g_open) {
		g_open->raise();
		g_open->activateWindow();
		return;
	}
	auto *dialog = new SceneBuilderDialog(parent);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	g_open = dialog;
	dialog->show();
}

QWidget *SceneBuilderDialog::page(QVBoxLayout **layout)
{
	auto *w = new QWidget(pages_);
	auto *l = new QVBoxLayout(w);
	l->setContentsMargins(28, 24, 28, 28);
	l->setSpacing(16);
	*layout = l;
	pages_->addWidget(w);
	return w;
}

SceneBuilderDialog::SceneBuilderDialog(QWidget *parent) : QDialog(parent)
{
	setObjectName(QStringLiteral("blufoxScenes"));
	setWindowTitle(T("Scenes.Title"));
	setWindowIcon(logoIcon());
	setFixedWidth(kWidth);
	colors_ = themeColors(parent ? parent->palette() : QApplication::palette());

	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);
	buildStepBar();
	outer->addWidget(stepBar_);
	pages_ = new QStackedWidget(this);
	outer->addWidget(pages_);

	QVBoxLayout *l = nullptr;

	// 1. Which scenes
	pageWidgets_[Scenes] = page(&l);
	l->addWidget(makeLabel(T("Scenes.Pick.Title"), "h1", pageWidgets_[Scenes], true));
	l->addWidget(makeLabel(T("Scenes.Pick.Text"), "p", pageWidgets_[Scenes], true));
	auto *grid = new QHBoxLayout();
	grid->setSpacing(10);
	for (SceneTemplate t : kAllTemplates) {
		Tile tile;
		tile.tpl = t;
		tile.button = new QPushButton(pageWidgets_[Scenes]);
		tile.button->setObjectName(QStringLiteral("sceneTile"));
		tile.button->setCheckable(true);
		tile.button->setChecked(true);
		tile.button->setFocusPolicy(Qt::StrongFocus);
		tile.button->setAutoDefault(false); // Space picks, Enter goes on
		tile.button->setCursor(Qt::PointingHandCursor);
		tile.button->setAccessibleName(sceneTitle(t));
		tile.button->setAccessibleDescription(T("Scenes.Pick.TileHint"));
		auto *col = new QVBoxLayout(tile.button);
		col->setContentsMargins(8, 8, 8, 10);
		col->setSpacing(8);
		tile.thumb = new QLabel(tile.button);
		tile.thumb->setFixedSize(kTileThumb, kTileThumb * 9 / 16);
		tile.thumb->setAttribute(Qt::WA_TransparentForMouseEvents);
		col->addWidget(tile.thumb);
		auto *row = new QHBoxLayout();
		row->setSpacing(8);
		tile.tick = new QLabel(tile.button);
		tile.tick->setFixedSize(18, 18);
		tile.tick->setAttribute(Qt::WA_TransparentForMouseEvents);
		tile.name = makeLabel(sceneTitle(t), "tileLabel", tile.button);
		tile.name->setAttribute(Qt::WA_TransparentForMouseEvents);
		row->addWidget(tile.tick);
		row->addWidget(tile.name, 1);
		col->addLayout(row);
		// a push button sizes itself by its text, not by what is inside it
		tile.button->setMinimumHeight(8 + kTileThumb * 9 / 16 + 8 + 22 + 10);
		connect(tile.button, &QPushButton::toggled, this, [this] { refreshTiles(); });
		grid->addWidget(tile.button);
		tiles_.push_back(tile);
	}
	l->addLayout(grid);

	// 2. Devices
	pageWidgets_[Devices] = page(&l);
	l->addWidget(makeLabel(T("Scenes.Devices.Title"), "h1", pageWidgets_[Devices], true));
	l->addWidget(makeLabel(T("Scenes.Devices.Text"), "p", pageWidgets_[Devices], true));
	auto deviceRow = [&](const char *icon, const QString &label, QComboBox **combo, QWidget *extra) {
		auto *row = new QHBoxLayout();
		row->setSpacing(16);
		auto *name = new QWidget(pageWidgets_[Devices]);
		name->setFixedWidth(120);
		auto *nameRow = new QHBoxLayout(name);
		nameRow->setContentsMargins(0, 0, 0, 0);
		nameRow->setSpacing(8);
		auto *ic = new QLabel(name);
		ic->setObjectName(QStringLiteral("devIcon"));
		ic->setProperty("icon", QString::fromLatin1(icon));
		ic->setFixedSize(18, 18);
		auto *text = makeLabel(label, "devLabel", name);
		nameRow->addWidget(ic);
		nameRow->addWidget(text, 1);
		row->addWidget(name);
		*combo = new QComboBox(pageWidgets_[Devices]);
		(*combo)->setObjectName(QStringLiteral("combo"));
		(*combo)->setAccessibleName(label);
		(*combo)->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		(*combo)->setMinimumContentsLength(18);
		text->setBuddy(*combo);
		row->addWidget(*combo, 1);
		row->addWidget(extra);
		l->addLayout(row);
	};
	cameraPreview_ = new SourcePreview(pageWidgets_[Devices]);
	cameraPreview_->setFixedSize(96, 54);
	cameraPreview_->setAccessibleName(T("Scenes.Devices.CameraPreview"));
	micMeter_ = new MicMeter(pageWidgets_[Devices]);
	micMeter_->setFixedWidth(96);
	gamePicture_ = new QLabel(pageWidgets_[Devices]);
	gamePicture_->setFixedSize(96, 54);
	deviceRow("cam", T("Scenes.Devices.Camera"), &camera_, cameraPreview_);
	deviceRow("mic", T("Scenes.Devices.Mic"), &mic_, micMeter_);
	deviceRow("game", T("Scenes.Devices.Game"), &game_, gamePicture_);
	game_->setItemDelegate(new TwoLineDelegate(game_, colors_));
	devicesNote_ = makeLabel(QString(), "note", pageWidgets_[Devices], true);
	l->addWidget(devicesNote_);
	connect(camera_, &QComboBox::currentIndexChanged, this, [this] { refreshDevicePreviews(); });
	connect(mic_, &QComboBox::currentIndexChanged, this, [this] { refreshDevicePreviews(); });
	connect(game_, &QComboBox::currentIndexChanged, this, [this] {
		game_->setToolTip(game_->currentData(Qt::UserRole + 1).toString());
		refreshDevicePreviews();
	});

	// 3. Looks right?
	pageWidgets_[Preview] = page(&l);
	auto *head = new QHBoxLayout();
	head->setSpacing(12);
	head->addWidget(makeLabel(T("Scenes.Preview.Title"), "h1", pageWidgets_[Preview]));
	head->addWidget(makeLabel(T("Scenes.Preview.Sub"), "note", pageWidgets_[Preview]), 1, Qt::AlignBottom);
	l->addLayout(head);
	bigPreview_ = new SourcePreview(pageWidgets_[Preview]);
	bigPreview_->setFixedSize(kWidth - 56, (kWidth - 56) * 9 / 16);
	bigPreview_->setAccessibleName(T("Scenes.Preview.Title"));
	l->addWidget(bigPreview_);
	tabs_ = new QWidget(pageWidgets_[Preview]);
	tabs_->setAccessibleName(T("Scenes.Preview.Tabs"));
	auto *tabRow = new QHBoxLayout(tabs_);
	tabRow->setContentsMargins(0, 0, 0, 0);
	tabRow->setSpacing(8);
	auto *tabGroup = new QButtonGroup(tabs_);
	tabGroup->setExclusive(true);
	for (SceneTemplate t : kAllTemplates) {
		auto *b = new QPushButton(sceneTitle(t), tabs_);
		b->setObjectName(QStringLiteral("sceneTab"));
		b->setCheckable(true);
		b->setFocusPolicy(Qt::StrongFocus);
		b->setAutoDefault(false);
		b->setCursor(Qt::PointingHandCursor);
		b->setProperty("tpl", int(t));
		tabGroup->addButton(b);
		tabRow->addWidget(b, 1);
		tabButtons_.push_back(b);
		connect(b, &QPushButton::clicked, this, [this, t] {
			previewTpl_ = t;
			refreshPreview();
		});
	}
	l->addWidget(tabs_);
	previewText_ = makeLabel(QString(), "p", pageWidgets_[Preview], true);
	l->addWidget(previewText_);
	previewNotes_ = new QVBoxLayout();
	previewNotes_->setSpacing(10);
	l->addLayout(previewNotes_);
	busyNotice_ = new Notice(pageWidgets_[Preview]);
	busyNotice_->hide();
	l->addWidget(busyNotice_);

	// Already there
	pageWidgets_[Exists] = page(&l);
	l->addWidget(makeLabel(T("Scenes.Exists.Title"), "h1", pageWidgets_[Exists], true));
	existsText_ = makeLabel(QString(), "p", pageWidgets_[Exists], true);
	l->addWidget(existsText_);
	updateChoice_ = new ChoiceCard(T("Scenes.Exists.Update"), T("Scenes.Exists.Update.Sub"), pageWidgets_[Exists]);
	secondChoice_ = new ChoiceCard(T("Scenes.Exists.Second"), QString(), pageWidgets_[Exists]);
	auto *existsGroup = new QButtonGroup(pageWidgets_[Exists]);
	existsGroup->addButton(updateChoice_);
	existsGroup->addButton(secondChoice_);
	updateChoice_->setChecked(true);
	l->addWidget(updateChoice_);
	l->addWidget(secondChoice_);

	// Building
	pageWidgets_[Building] = page(&l);
	l->addWidget(makeLabel(T("Scenes.Building.Title"), "h1", pageWidgets_[Building], true));
	buildBar_ = new QProgressBar(pageWidgets_[Building]);
	buildBar_->setObjectName(QStringLiteral("meter"));
	buildBar_->setProperty("tone", QStringLiteral("ember"));
	buildBar_->setTextVisible(false);
	buildBar_->setAccessibleName(T("Scenes.Building.Title"));
	l->addWidget(buildBar_);
	buildList_ = new QVBoxLayout();
	buildList_->setSpacing(12);
	l->addLayout(buildList_);

	// Done
	pageWidgets_[Done] = page(&l);
	doneMark_ = new BigMark(pageWidgets_[Done]);
	l->addWidget(doneMark_);
	doneTitle_ = makeLabel(QString(), "h1", pageWidgets_[Done], true);
	doneText_ = makeLabel(QString(), "p", pageWidgets_[Done], true);
	l->addWidget(doneTitle_);
	l->addWidget(doneText_);
	doneThumbs_ = new QHBoxLayout();
	doneThumbs_->setSpacing(8);
	l->addLayout(doneThumbs_);

	// Failed
	pageWidgets_[Failed] = page(&l);
	failMark_ = new BigMark(pageWidgets_[Failed]);
	l->addWidget(failMark_);
	l->addWidget(makeLabel(T("Scenes.Failed.Title"), "h1", pageWidgets_[Failed], true));
	failText_ = makeLabel(QString(), "p", pageWidgets_[Failed], true);
	l->addWidget(failText_);

	// Footer: Back or Cancel on the left, one ember button on the right.
	footer_ = new QFrame(this);
	footer_->setObjectName(QStringLiteral("footer"));
	auto *fr = new QHBoxLayout(footer_);
	fr->setContentsMargins(20, 14, 20, 14);
	fr->setSpacing(8);
	leftBtn_ = makeButton(T("Wizard.Back"), "quiet", 40, footer_);
	quietBtn_ = makeButton(T("Common.Cancel"), "quiet", 40, footer_);
	primaryBtn_ = makeButton(T("Wizard.Next"), "primary", 40, footer_);
	fr->addWidget(leftBtn_);
	fr->addStretch(1);
	fr->addWidget(quietBtn_);
	fr->addWidget(primaryBtn_);
	outer->addWidget(footer_);
	for (QPushButton *b : {leftBtn_, quietBtn_, primaryBtn_})
		b->setAutoDefault(true);
	primaryBtn_->setDefault(true);

	connect(leftBtn_, &QPushButton::clicked, this, [this] {
		switch (page_) {
		case Scenes:
			reject();
			break;
		case Devices:
			showPage(Scenes);
			break;
		case Preview:
			showPage(Devices);
			break;
		case Exists:
			showPage(Preview);
			break;
		default:
			break;
		}
	});
	connect(quietBtn_, &QPushButton::clicked, this, [this] {
		if (page_ == Building)
			cancelBuild();
		else if (page_ == Done)
			later();
		else
			reject();
	});
	connect(primaryBtn_, &QPushButton::clicked, this, [this] {
		switch (page_) {
		case Scenes:
			showPage(Devices);
			break;
		case Devices:
			showPage(Preview);
			break;
		case Preview:
			startBuild();
			break;
		case Exists:
			runBuild(updateChoice_->isChecked() ? targetCollection_
							    : newCollectionName(QString::fromLatin1(kCollectionName)),
				 !updateChoice_->isChecked());
			break;
		case Done:
			switchNow_ = true;
			accept();
			break;
		case Failed:
			accept();
			break;
		default:
			break;
		}
	});

	stepTimer_.setSingleShot(true);
	connect(&stepTimer_, &QTimer::timeout, this, &SceneBuilderDialog::buildStep);
	connect(&SceneSync::instance(), &SceneSync::changed, this, [this] {
		if (page_ == Preview && SceneSync::instance().hasLayout() && !layoutLoaded_) {
			layout_ = SceneSync::instance().layout();
			layoutLoaded_ = true;
			refreshPreview();
		}
	});

	applyTheme();
	fillDevices();
	loadLayout();
	showPage(Scenes);
}

SceneBuilderDialog::~SceneBuilderDialog()
{
	cameraPreview_->setSource(nullptr);
	bigPreview_->setSource(nullptr);
	micMeter_->setSource(nullptr);
	kit_.clear();
}

void SceneBuilderDialog::buildStepBar()
{
	stepBar_ = new QFrame(this);
	auto *row = new QHBoxLayout(stepBar_);
	row->setContentsMargins(28, 18, 28, 0);
	row->setSpacing(10);
	stepBar_->setAccessibleName(T("Scenes.Steps"));
	for (int i = 0; i < 3; ++i) {
		auto *col = new QVBoxLayout();
		col->setSpacing(8);
		stepBars_[i] = new QFrame(stepBar_);
		stepBars_[i]->setObjectName(QStringLiteral("stepBar"));
		stepLabels_[i] = new QLabel(stepBar_);
		stepLabels_[i]->setObjectName(QStringLiteral("stepLabel"));
		stepLabels_[i]->setTextFormat(Qt::RichText);
		col->addWidget(stepBars_[i]);
		col->addWidget(stepLabels_[i]);
		row->addLayout(col, 1);
	}
}

void SceneBuilderDialog::applyTheme()
{
	setStyleSheet(dialogStyleSheet(colors_, objectName()));
	for (QLabel *ic : findChildren<QLabel *>(QStringLiteral("devIcon")))
		ic->setPixmap(lineIcon(ic->property("icon").toString(), colors_.text2, 18, devicePixelRatioF()));
	micMeter_->setColors(colors_.ok, colors_.warn, colors_.bad, colors_.line);
	doneMark_->set("ok", colors_);
	failMark_->set("warn", colors_);
	gamePicture_->setPixmap(scenePixmap(samplePlan(SceneTemplate::Gameplay, false, GameMode::AnyFullscreen), 96,
					    devicePixelRatioF())
					.copy());
	refreshTiles();
}

void SceneBuilderDialog::refreshTiles()
{
	const qreal dpr = devicePixelRatioF();
	int picked = 0;
	for (Tile &t : tiles_) {
		t.thumb->setPixmap(scenePixmap(samplePlan(t.tpl), kTileThumb, dpr));
		t.tick->setPixmap(tickBox(t.button->isChecked(), colors_, dpr));
		picked += t.button->isChecked() ? 1 : 0;
	}
	if (page_ == Scenes)
		primaryBtn_->setEnabled(picked > 0);
}

std::vector<SceneTemplate> SceneBuilderDialog::pickedTemplates() const
{
	std::vector<SceneTemplate> out;
	for (const Tile &t : tiles_)
		if (t.button->isChecked())
			out.push_back(t.tpl);
	return out;
}

void SceneBuilderDialog::fillDevices()
{
	devices_ = listDevices();
	camera_->clear();
	for (const DeviceItem &d : devices_.cameras)
		camera_->addItem(d.name, d.value);
	camera_->addItem(T("Scenes.Devices.NoCamera"), QString());
	mic_->clear();
	for (const DeviceItem &d : devices_.mics)
		mic_->addItem(d.name, d.value);
	mic_->addItem(T("Scenes.Devices.NoMic"), QString());
	game_->clear();
	for (int i = 0; i < devices_.games.size(); ++i) {
		const GameItem &g = devices_.games[i];
		game_->addItem(g.name, i);
		game_->setItemData(i, g.sub, Qt::UserRole + 1);
		game_->setItemData(i, g.name + QStringLiteral(", ") + g.sub, Qt::AccessibleTextRole);
	}
	// the list shows every choice (two lines each) without scrolling
	game_->setMaxVisibleItems(8);
	game_->view()->setMinimumHeight(qMin<int>(int(devices_.games.size()), 8) * 54 + 4);
	QStringList notes;
	if (devices_.cameras.isEmpty())
		notes << T(devices_.cameraSupported ? "Scenes.Devices.NoCameraFound" : "Scenes.Missing.Camera");
	if (devices_.mics.isEmpty())
		notes << T(devices_.micSupported ? "Scenes.Devices.NoMicFound" : "Scenes.Missing.Mic");
	for (const QString &key : devices_.missing)
		notes << T(key);
	devicesNote_->setText(notes.join(QLatin1Char(' ')));
	devicesNote_->setVisible(!notes.isEmpty());
}

void SceneBuilderDialog::refreshDevicePreviews()
{
	if (page_ != Devices)
		return;
	const QString cam = camera_->currentData().toString();
	cameraPreview_->setFallback([this, cam](QPainter &p, const QRectF &r) {
		p.setRenderHint(QPainter::Antialiasing);
		p.fillRect(r, colors_.base);
		if (cam.isEmpty()) {
			p.setPen(colors_.text3);
			QFont f = p.font();
			f.setPixelSize(12);
			p.setFont(f);
			p.drawText(r, Qt::AlignCenter, T("Scenes.Devices.Off"));
		} else {
			PlannedPart part;
			part.role = PartRole::Camera;
			ScenePlan plan;
			part.rect = {0, 0, kRefWidth, kRefHeight};
			plan.parts.push_back(part);
			paintScenePlan(p, r, plan);
		}
	});
	cameraPreview_->setSource(kit_.camera(cam));
	micMeter_->setSource(kit_.mic(mic_->currentData().toString()));
	const int gi = game_->currentData().toInt();
	const bool game = gi >= 0 && gi < devices_.games.size() && devices_.games[gi].mode != GameMode::None;
	gamePicture_->setVisible(game);
}

BuildChoices SceneBuilderDialog::choices() const
{
	BuildChoices c;
	c.templates = pickedTemplates();
	c.camera = camera_->currentData().toString();
	c.cameraName = c.camera.isEmpty() ? QString() : camera_->currentText();
	c.mic = mic_->currentData().toString();
	const int gi = game_->currentData().toInt();
	if (gi >= 0 && gi < devices_.games.size())
		c.game = devices_.games[gi];
	return c;
}

void SceneBuilderDialog::loadLayout()
{
	SceneSync::instance().fetch([this, guard = QPointer<SceneBuilderDialog>(this)](bool ok) {
		if (!guard)
			return;
		if (ok) {
			layout_ = SceneSync::instance().layout();
			layoutLoaded_ = true;
		}
		if (page_ == Preview) {
			refreshPreview();
			refreshPreviewNotes();
		}
	});
}

void SceneBuilderDialog::refreshPreview()
{
	const BuildChoices c = choices();
	const PlanResult plan = planScenes(planInput(c, layout_));
	if (plan.scenes.empty())
		return;
	const ScenePlan *shown = &plan.scenes.front();
	for (const ScenePlan &s : plan.scenes)
		if (s.tpl == previewTpl_)
			shown = &s;
	previewTpl_ = shown->tpl;
	for (QPushButton *b : tabButtons_) {
		const auto t = SceneTemplate(b->property("tpl").toInt());
		const bool picked = std::find(c.templates.begin(), c.templates.end(), t) != c.templates.end();
		b->setVisible(picked);
		b->setChecked(t == previewTpl_);
	}
	tabs_->setVisible(c.templates.size() > 1);
	const ScenePlan planCopy = *shown;
	bigPreview_->setFallback([planCopy](QPainter &p, const QRectF &r) { paintScenePlan(p, r, planCopy); });
	bigPreview_->setSource(kit_.scene(*shown, c, layout_));
	bigPreview_->setAccessibleDescription(sceneTitle(shown->tpl));
}

void SceneBuilderDialog::refreshPreviewNotes()
{
	clearLayout(previewNotes_);
	const SceneSync &sync = SceneSync::instance();
	const PlanResult plan = planScenes(planInput(choices(), layout_));
	auto note = [&](const QString &text) {
		previewNotes_->addWidget(makeLabel(text, "note", pageWidgets_[Preview], true));
	};
	if (!layoutLoaded_) {
		if (sync.lastError() == LayoutError::NeedsReconnect) {
			auto *n = new Notice(pageWidgets_[Preview]);
			n->set("info", T("Scenes.Preview.Reconnect.Title"), T("Scenes.Preview.Reconnect"), colors_);
			auto *again = makeButton(T("Scenes.Preview.Reconnect.Action"), "secondary", 34, n);
			connect(again, &QPushButton::clicked, this, [this] {
				reject();
				SetupWizard::showConnect(parentWidget());
			});
			n->actions()->addWidget(again);
			n->actions()->addStretch(1);
			previewNotes_->addWidget(n);
		} else if (sync.lastError() != LayoutError::None) {
			auto *n = new Notice(pageWidgets_[Preview]);
			n->set("warn", T("Scenes.Preview.Unreachable.Title"), T("Scenes.Preview.Unreachable"), colors_);
			auto *again = makeButton(T("Scenes.Preview.TryAgain"), "secondary", 34, n);
			connect(again, &QPushButton::clicked, this, [this] { loadLayout(); });
			n->actions()->addWidget(again);
			n->actions()->addStretch(1);
			previewNotes_->addWidget(n);
		}
	} else if (!layout_.links && !layout_.overlays.isEmpty()) {
		note(T("Scenes.Preview.NoLinks"));
	} else if (layout_.overlays.isEmpty()) {
		note(T("Scenes.Preview.NoOverlays"));
	} else if (plan.overlaysUsed > 0) {
		note(T("Scenes.Preview.Key"));
	}
	if (plan.skippedCombinedChat)
		note(T("Scenes.Preview.CombinedChat"));
	if (!SourcePreview::liveSupported())
		note(T("Scenes.Preview.Painted"));
}

void SceneBuilderDialog::showPage(Page p)
{
	const Page before = page_;
	page_ = p;
	pages_->setCurrentWidget(pageWidgets_[p]);
	const bool steps = p == Scenes || p == Devices || p == Preview;
	stepBar_->setVisible(steps);
	if (steps) {
		const int step = p == Scenes ? 0 : (p == Devices ? 1 : 2);
		const char *names[] = {"Scenes.Step.Scenes", "Scenes.Step.Devices", "Scenes.Step.Preview"};
		for (int i = 0; i < 3; ++i) {
			const char *state = i < step ? "done" : (i == step ? "now" : "todo");
			stepBars_[i]->setProperty("state", QString::fromLatin1(state));
			stepLabels_[i]->setProperty("state", QString::fromLatin1(state));
			repolish(stepBars_[i]);
			repolish(stepLabels_[i]);
			const QString text = QStringLiteral("%1. %2").arg(i + 1).arg(T(names[i]));
			QString html = text.toHtmlEscaped();
			if (i < step)
				html = QStringLiteral("<span style=\"color:%1;\">&#10003;</span>&nbsp;%2")
					       .arg(colors_.ok.name(), html);
			stepLabels_[i]->setText(html);
			stepLabels_[i]->setAccessibleName(
				text + QStringLiteral(", ") +
				(i < step ? T("Wizard.Step.Done")
					  : (i == step ? T("Wizard.Step.Now") : T("Wizard.Step.Todo"))));
		}
		setAccessibleDescription(stepLabels_[step]->accessibleName());
	}

	// Live previews only on their own page (a camera is in use only while seen).
	if (before == Devices && p != Devices) {
		cameraPreview_->setSource(nullptr);
		micMeter_->setSource(nullptr);
	}
	if (before == Preview && p != Preview)
		bigPreview_->setSource(nullptr);

	leftBtn_->show();
	quietBtn_->hide();
	primaryBtn_->show();
	primaryBtn_->setEnabled(true);
	leftBtn_->setText(T("Wizard.Back"));
	switch (p) {
	case Scenes:
		leftBtn_->setText(T("Common.Cancel"));
		primaryBtn_->setText(T("Wizard.Next"));
		refreshTiles();
		break;
	case Devices:
		primaryBtn_->setText(T("Wizard.Next"));
		refreshDevicePreviews();
		break;
	case Preview:
		primaryBtn_->setText(T("Scenes.Build"));
		previewText_->setText(T("Scenes.Preview.Collection").arg(QString::fromLatin1(kCollectionName)));
		busyNotice_->hide();
		refreshPreview();
		refreshPreviewNotes();
		break;
	case Exists:
		primaryBtn_->setText(T("Scenes.Continue"));
		break;
	case Building:
		leftBtn_->hide();
		quietBtn_->setText(T("Common.Cancel"));
		quietBtn_->show();
		primaryBtn_->hide();
		break;
	case Done:
		leftBtn_->hide();
		if (!previousCollection_.isEmpty() && previousCollection_ != targetCollection_) {
			quietBtn_->setText(T("Scenes.Done.Later"));
			quietBtn_->show();
			primaryBtn_->setText(T("Scenes.Done.Switch"));
		} else {
			primaryBtn_->setText(T("Common.Close"));
		}
		break;
	case Failed:
		leftBtn_->hide();
		primaryBtn_->setText(T("Common.Close"));
		break;
	}
	describe(primaryBtn_, primaryBtn_->text());
	pages_->currentWidget()->adjustSize();
	pages_->setFixedHeight(pages_->currentWidget()->sizeHint().height());
	adjustSize();
	if (p == Devices)
		camera_->setFocus();
	else if (p == Scenes && !tiles_.empty())
		tiles_.front().button->setFocus();
	else if (primaryBtn_->isVisible())
		primaryBtn_->setFocus();
	else if (quietBtn_->isVisible())
		quietBtn_->setFocus();
}

void SceneBuilderDialog::startBuild()
{
	if (outputsActive()) {
		busyNotice_->set("warn", T("Scenes.Busy.Title"), T("Scenes.Busy.Text"), colors_);
		busyNotice_->show();
		pages_->currentWidget()->adjustSize();
		pages_->setFixedHeight(pages_->currentWidget()->sizeHint().height());
		adjustSize();
		return;
	}
	// A collection by that name already? Ask: update it, or make a second one.
	QString existing;
	const QString remembered = Config::instance().scenesCollection;
	for (const QString &name : sceneCollections()) {
		if (!remembered.isEmpty() && name == remembered)
			existing = name;
		else if (existing.isEmpty() && sameName(name.toStdString(), std::string(kCollectionName)))
			existing = name;
	}
	if (!existing.isEmpty()) {
		targetCollection_ = existing;
		existsText_->setText(T("Scenes.Exists.Text").arg(existing));
		secondChoice_->deleteLater();
		secondChoice_ = new ChoiceCard(
			T("Scenes.Exists.Second"),
			T("Scenes.Exists.Second.Sub").arg(newCollectionName(QString::fromLatin1(kCollectionName))),
			pageWidgets_[Exists]);
		secondChoice_->setColors(colors_);
		updateChoice_->setColors(colors_);
		auto *group = new QButtonGroup(secondChoice_);
		group->addButton(updateChoice_);
		group->addButton(secondChoice_);
		updateChoice_->setChecked(true);
		static_cast<QVBoxLayout *>(pageWidgets_[Exists]->layout())->addWidget(secondChoice_);
		showPage(Exists);
		return;
	}
	runBuild(newCollectionName(QString::fromLatin1(kCollectionName)), true);
}

void SceneBuilderDialog::runBuild(const QString &collection, bool fresh)
{
	if (outputsActive()) {
		showPage(Preview);
		startBuild();
		return;
	}
	const BuildChoices c = choices();
	// Previews let go of the camera and mic before the real sources open them.
	cameraPreview_->setSource(nullptr);
	bigPreview_->setSource(nullptr);
	micMeter_->setSource(nullptr);
	kit_.clear();

	previousCollection_ = currentSceneCollection();
	targetCollection_ = collection;
	freshCollection_ = fresh;
	switching_ = true;
	bool made = true;
	if (fresh)
		made = obs_frontend_add_scene_collection(collection.toUtf8().constData());
	else if (currentSceneCollection() != collection)
		obs_frontend_set_current_scene_collection(collection.toUtf8().constData());
	switching_ = false;
	if (!made) {
		fail(T("Scenes.Failed.Collection").arg(collection));
		return;
	}
	if (currentSceneCollection() != collection) {
		fail(T("Scenes.Failed.Collection").arg(collection));
		return;
	}
	writer_ = std::make_unique<SceneWriter>(c, layout_, fresh);
	building_ = true;
	buildIndex_ = 0;
	clearLayout(buildList_);
	lines_.clear();
	const qreal dpr = devicePixelRatioF();
	for (int i = 0; i < writer_->sceneCount(); ++i) {
		auto *row = new QHBoxLayout();
		row->setSpacing(12);
		Line line;
		line.mark = new QLabel(pageWidgets_[Building]);
		line.mark->setFixedSize(18, 18);
		line.mark->setPixmap(ringPixmap(colors_, dpr));
		line.spinner = new Spinner(18, pageWidgets_[Building]);
		line.spinner->setColor(colors_.emberText);
		line.spinner->hide();
		line.text = makeLabel(writer_->sceneName(i), "buildLine", pageWidgets_[Building]);
		line.text->setProperty("state", QStringLiteral("todo"));
		row->addWidget(line.mark);
		row->addWidget(line.spinner);
		row->addWidget(line.text, 1);
		buildList_->addLayout(row);
		lines_.push_back(line);
	}
	buildBar_->setRange(0, qMax(1, writer_->sceneCount()));
	buildBar_->setValue(0);
	showPage(Building);
	stepTimer_.start(reducedMotion() ? 0 : 120);
}

void SceneBuilderDialog::buildStep()
{
	if (!writer_ || !building_)
		return;
	const int i = buildIndex_;
	if (i >= writer_->sceneCount()) {
		finishBuild();
		return;
	}
	Line &line = lines_[size_t(i)];
	line.mark->hide();
	line.spinner->show();
	line.text->setProperty("state", QStringLiteral("now"));
	repolish(line.text);
	line.text->setAccessibleName(T("Scenes.Building.Now").arg(line.text->text()));
	// Let the line show its spinner before the work (scene creation is quick).
	QTimer::singleShot(reducedMotion() ? 0 : kStepMinMs, this, [this, i] {
		if (!writer_ || !building_ || buildIndex_ != i)
			return;
		const bool ok = writer_->writeScene(i);
		Line &finished = lines_[size_t(i)];
		finished.spinner->hide();
		finished.mark->setPixmap(lineIcon(ok ? QStringLiteral("check") : QStringLiteral("warn"),
						  ok ? colors_.ok : colors_.warn, 18, devicePixelRatioF()));
		finished.mark->show();
		finished.text->setProperty("state", QStringLiteral("done"));
		repolish(finished.text);
		finished.text->setAccessibleName(
			T(ok ? "Scenes.Building.Done" : "Scenes.Building.Skipped").arg(finished.text->text()));
		buildBar_->setValue(i + 1);
		++buildIndex_;
		stepTimer_.start(0);
	});
}

void SceneBuilderDialog::cancelBuild()
{
	if (!building_)
		return;
	building_ = false;
	stepTimer_.stop();
	if (writer_)
		writer_->rollback();
	writer_.reset();
	const QString previous = previousCollection_;
	const bool back = !previous.isEmpty() && currentSceneCollection() != previous;
	reject();
	if (back)
		QTimer::singleShot(0, qApp, [previous] {
			obs_frontend_set_current_scene_collection(previous.toUtf8().constData());
		});
}

void SceneBuilderDialog::finishBuild()
{
	building_ = false;
	writer_->finish();
	const int n = writer_->sceneCount();
	SceneSync::instance().builtInto(targetCollection_);
	doneTitle_->setText(n == 1 ? T("Scenes.Done.One") : T("Scenes.Done.Many").arg(n));
	doneText_->setText(freshCollection_ ? T("Scenes.Done.Text").arg(targetCollection_)
					    : T("Scenes.Done.Updated").arg(targetCollection_));
	clearLayout(doneThumbs_);
	const qreal dpr = devicePixelRatioF();
	for (const ScenePlan &s : writer_->plan().scenes) {
		auto *thumb = new QLabel(pageWidgets_[Done]);
		thumb->setPixmap(scenePixmap(s, 88, dpr));
		thumb->setAccessibleName(sceneTitle(s.tpl));
		thumb->setToolTip(sceneTitle(s.tpl));
		doneThumbs_->addWidget(thumb);
	}
	doneThumbs_->addStretch(1);
	writer_.reset();
	showPage(Done);
}

void SceneBuilderDialog::fail(const QString &text)
{
	building_ = false;
	failText_->setText(text);
	showPage(Failed);
}

void SceneBuilderDialog::later()
{
	// Back to the collection that was open before, once this dialog is gone
	// (switching closes OBS's dialogs). Only "Switch now" keeps the new one.
	const QString previous = previousCollection_;
	const bool back = !previous.isEmpty() && currentSceneCollection() != previous;
	page_ = Failed; // closing again does nothing more
	QDialog::reject();
	if (back)
		QTimer::singleShot(0, qApp, [previous] {
			obs_frontend_set_current_scene_collection(previous.toUtf8().constData());
		});
}

void SceneBuilderDialog::reject()
{
	if (building_) {
		cancelBuild();
		return;
	}
	// Escape or the window's close button on "ready" is Later, not Switch now.
	if (page_ == Done && !switchNow_) {
		later();
		return;
	}
	QDialog::reject();
}

void SceneBuilderDialog::closeEvent(QCloseEvent *e)
{
	// OBS closes its dialogs while it switches scene collections; Escape and
	// the window's close button cancel a build through reject() instead.
	if (switching_ || (building_ && e->spontaneous() == false)) {
		e->ignore();
		return;
	}
	QDialog::closeEvent(e);
}

void SceneBuilderDialog::keyPressEvent(QKeyEvent *e)
{
	// Enter does the main thing; on a focused button, Enter presses that.
	if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !focusWidget()->inherits("QAbstractButton") &&
	    !focusWidget()->inherits("QComboBox") && primaryBtn_->isVisible() && primaryBtn_->isEnabled()) {
		primaryBtn_->click();
		return;
	}
	QDialog::keyPressEvent(e);
}

void SceneBuilderDialog::showEvent(QShowEvent *e)
{
	QDialog::showEvent(e);
	// The style sheet's fonts are in place now: measure the page again.
	QTimer::singleShot(0, this, [this] { showPage(page_); });
}

} // namespace blufox
