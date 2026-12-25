// SPDX-License-Identifier: GPL-2.0-or-later
// Pages that open over the Live tab and go back with the arrow or Escape:
// the quick action editor (P5-Actions), stream info (P5-Category), stream
// health (P4-Health), recording and replays (P4-Record) and hotkeys (P4-Setup).
#include "dock.hpp"
#include "dock_internal.hpp"
#include "i18n.hpp"
#include "obs_preview.hpp"
#include "quick_runner.hpp"
#include "widgets.hpp"

#include "../core/quality.hpp"
#include "../multistream/config.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/live_service.hpp"
#include "../scenes/obs_control.hpp"

#include <obs.hpp>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>

namespace blufox {

using namespace dock;

namespace {

constexpr const char *kActionMime = "application/x-blufox-live-action";

// A row of a settings card: what it is on the left, the control on the right.
QFrame *settingsRow(QWidget *parent, const QString &label, QWidget *control, bool first)
{
	auto *row = new QFrame(parent);
	row->setObjectName(QStringLiteral("settingsRow"));
	row->setProperty("first", first);
	auto *l = new QHBoxLayout(row);
	l->setContentsMargins(0, 8, 0, 8);
	l->setSpacing(10);
	auto *name = makeLabel(label, "settingsLabel", row);
	name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	l->addWidget(name, 1);
	if (control) {
		control->setParent(row);
		l->addWidget(control);
	}
	return row;
}

QComboBox *makeCombo(QWidget *parent, const QString &name)
{
	auto *c = new QComboBox(parent);
	c->setObjectName(QStringLiteral("dockCombo"));
	c->setAccessibleName(name);
	c->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	return c;
}

QFrame *barRow(QWidget *parent, const QString &left, const QString &right, int percent, const char *tone)
{
	auto *w = new QFrame(parent);
	auto *col = new QVBoxLayout(w);
	col->setContentsMargins(0, 6, 0, 6);
	col->setSpacing(6);
	auto *head = new QHBoxLayout();
	auto *l = makeLabel(left, "detailKey", w);
	l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	head->addWidget(l, 1);
	head->addWidget(makeLabel(right, "detailValue", w));
	col->addLayout(head);
	auto *bar = new QProgressBar(w);
	bar->setObjectName(QStringLiteral("meter"));
	bar->setTextVisible(false);
	bar->setRange(0, 100);
	bar->setValue(qBound(0, percent, 100));
	bar->setAccessibleName(left + QStringLiteral(": ") + right);
	if (tone[0] != '\0')
		bar->setProperty("tone", QString::fromLatin1(tone));
	col->addWidget(bar);
	return w;
}

} // namespace

QWidget *BluFoxDock::sheetFrame(const QString &title, const QString &sub, QVBoxLayout **body, QWidget **footer)
{
	auto *page = new QWidget(liveStack_);
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);
	auto *scroll = new QScrollArea(page);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll);
	content->setObjectName(QStringLiteral("scrollContent"));
	scroll->setWidget(content);
	auto *col = new QVBoxLayout(content);
	col->setContentsMargins(14, 12, 14, 14);
	col->setSpacing(14);
	auto *head = new QHBoxLayout();
	head->setSpacing(6);
	QToolButton *back = makeIconButton(QStringLiteral("chevl"), T("Common.Back"), content);
	back->setProperty("back", true);
	connect(back, &QToolButton::clicked, this, [this] { showSheet(Sheet::None); });
	head->addWidget(back, 0, Qt::AlignTop);
	auto *titles = new QVBoxLayout();
	titles->setSpacing(3);
	titles->addWidget(makeLabel(title, "pageTitle", content, true));
	if (!sub.isEmpty()) {
		auto *s = makeLabel(sub, "pageNote", content, true);
		s->setObjectName(QStringLiteral("pageNote"));
		titles->addWidget(s);
	}
	head->addLayout(titles, 1);
	col->addLayout(head);
	auto *bodyHost = new QVBoxLayout();
	bodyHost->setSpacing(14);
	col->addLayout(bodyHost);
	col->addStretch(1);
	outer->addWidget(scroll, 1);
	if (body)
		*body = bodyHost;
	if (footer) {
		auto *bar = new QFrame(page);
		bar->setObjectName(QStringLiteral("pinnedBar"));
		auto *bl = new QHBoxLayout(bar);
		bl->setContentsMargins(14, 12, 14, 14);
		bl->setSpacing(8);
		outer->addWidget(bar);
		*footer = bar;
	}
	return page;
}

void BluFoxDock::showSheet(Sheet sheet)
{
	if (sheet == Sheet::Health && !live_)
		sheet = Sheet::None;
	openSheet_ = sheet;
	if (tab_ != Tab::Live && sheet != Sheet::None)
		showTab(Tab::Live);
	QWidget *page = liveHome_;
	switch (sheet) {
	case Sheet::None:
		break;
	case Sheet::Actions:
		page = actionsSheet_;
		break;
	case Sheet::StreamInfo:
		page = infoSheet_;
		break;
	case Sheet::Health:
		page = healthSheet_;
		refreshHealthSheet(OutputManager::instance().statuses());
		break;
	case Sheet::Recording:
		page = recordSheet_;
		refreshRecordingSheet();
		break;
	case Sheet::Hotkeys:
		page = hotkeysSheet_;
		refreshHotkeysSheet();
		break;
	}
	liveStack_->setCurrentWidget(page);
	// The keyboard lands on the page's way back.
	if (QToolButton *back = page->findChild<QToolButton *>(); back && sheet != Sheet::None)
		back->setFocus(Qt::OtherFocusReason);
	if (sheet == Sheet::None)
		QTimer::singleShot(0, this, &BluFoxDock::takeSnapshots);
}

// --- quick action editor -------------------------------------------------------

QWidget *BluFoxDock::buildActionsSheet()
{
	QVBoxLayout *body = nullptr;
	QWidget *footer = nullptr;
	QWidget *page = sheetFrame(T("Actions.Title"), T("Actions.Sub"), &body, &footer);
	editColumns_ = new Segmented(page);
	editColumns_->setItems({QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("4")},
			       {T("Actions.Columns").arg(2), T("Actions.Columns").arg(3), T("Actions.Columns").arg(4)});
	editColumns_->setAccessibleName(T("Actions.ColumnsName"));
	connect(editColumns_, &Segmented::chosen, this, [this](const QString &id) {
		editLayout_.columns = id.toInt();
		refreshActionsEditor();
	});
	body->addWidget(editColumns_);
	editGrid_ = new QWidget(page);
	editGrid_->setAccessibleName(T("Actions.Title"));
	editGrid_->setAcceptDrops(true);
	editGrid_->installEventFilter(this);
	editGridLayout_ = new QGridLayout(editGrid_);
	editGridLayout_->setContentsMargins(0, 0, 0, 0);
	editGridLayout_->setSpacing(8);
	editAdd_ = new ActionTile(editGrid_);
	editAdd_->setEditing(true);
	connect(editAdd_, &ActionTile::clicked, this, [this] {
		QMenu menu(this);
		menu.setStyleSheet(menuStyleSheet(colors_));
		for (const QuickAction a : moreQuickActions(editLayout_)) {
			const QuickActionInfo &info = quickActionInfo(a);
			const bool works = LiveService::instance().canRun(a);
			// Say why when BluFox told us (song requests are off), else "not available yet".
			const QString why = a == QuickAction::SkipSong && LiveService::instance().songsOff()
						    ? T("Actions.SongsOff").arg(T(info.labelKey))
						    : T("Actions.NotYet").arg(T(info.labelKey));
			QAction *act = menu.addAction(lineIconSet(QString::fromLatin1(info.icon), colors_.text2,
								  colors_.text3),
						      works ? T(info.labelKey) : why);
			act->setEnabled(works);
			connect(act, &QAction::triggered, this, [this, a] {
				if (addQuickAction(editLayout_, a)) {
					editSelected_ = int(editLayout_.chosen.size()) - 1;
					refreshActionsEditor();
				}
			});
		}
		menu.exec(editAdd_->mapToGlobal(QPoint(0, editAdd_->height())));
	});
	body->addWidget(editGrid_);
	editSelectedHead_ = new SectionHead(QString(), page);
	body->addWidget(editSelectedHead_);
	editSettings_ = makeCard(page, &editSettingsLayout_, 12, 2);
	body->addWidget(editSettings_);
	body->addWidget(makeLabel(T("Actions.KeysHint"), "hint", page, true));

	auto *fl = static_cast<QHBoxLayout *>(footer->layout());
	QPushButton *cancel = makeButton(T("Common.Cancel"), "quiet", 38, footer);
	connect(cancel, &QPushButton::clicked, this, [this] { showSheet(Sheet::None); });
	QPushButton *save = makeButton(T("Common.Save"), "primary", 38, footer);
	connect(save, &QPushButton::clicked, this, [this] {
		QuickRunner::instance().setLayout(editLayout_);
		showSheet(Sheet::None);
		flash(T("Actions.Saved"));
	});
	fl->addWidget(cancel);
	fl->addStretch(1);
	fl->addWidget(save);
	return page;
}

void BluFoxDock::openActionsEditor()
{
	editLayout_ = QuickRunner::instance().layout();
	editSelected_ = editLayout_.chosen.empty() ? -1 : 0;
	showSheet(Sheet::Actions);
	refreshActionsEditor();
}

void BluFoxDock::refreshActionsEditor()
{
	if (!colors_.ember.isValid() || !editGrid_)
		return;
	const int columns = qBound(2, editLayout_.columns, 4);
	editColumns_->setCurrent(QString::number(columns));
	const int n = int(editLayout_.chosen.size());
	while (int(editTiles_.size()) > n) {
		editTiles_.back()->deleteLater();
		editTiles_.pop_back();
	}
	while (int(editTiles_.size()) < n) {
		auto *t = new ActionTile(editGrid_);
		t->setEditing(true);
		t->installEventFilter(this);
		connect(t, &ActionTile::clicked, this, [this, t] {
			const auto it = std::find(editTiles_.begin(), editTiles_.end(), t);
			if (it != editTiles_.end()) {
				editSelected_ = int(it - editTiles_.begin());
				refreshActionsEditor();
			}
		});
		editTiles_.push_back(t);
	}
	QuickRunner &runner = QuickRunner::instance();
	for (int i = 0; i < n; ++i) {
		ActionTile *t = editTiles_[size_t(i)];
		const QuickAction a = editLayout_.chosen[size_t(i)];
		const QuickActionInfo &info = quickActionInfo(a);
		const QString note = a == QuickAction::RunAd
					     ? QString::fromStdString(formatDuration(editLayout_.ad.lengthSeconds))
					     : QString();
		t->set(QString::fromLatin1(info.icon), T(info.labelKey), note, runner.hotkeyText(a));
		t->setColors(colors_);
		t->setSelected(i == editSelected_);
		t->setProperty("index", i);
		t->setAccessibleDescription(T("Actions.TileHint"));
		editGridLayout_->removeWidget(t);
		editGridLayout_->addWidget(t, i / columns, i % columns);
	}
	editAdd_->set(QStringLiteral("plus"), T("Actions.Add"), QString(), QString());
	editAdd_->setColors(colors_);
	editGridLayout_->removeWidget(editAdd_);
	editAdd_->setVisible(n < kMaxQuickActions);
	editGridLayout_->addWidget(editAdd_, n / columns, n % columns);
	for (int c = 0; c < 4; ++c)
		editGridLayout_->setColumnStretch(c, c < columns ? 1 : 0);
	refreshActionSettings();
}

void BluFoxDock::refreshActionSettings()
{
	clearLayout(editSettingsLayout_);
	const bool any = editSelected_ >= 0 && editSelected_ < int(editLayout_.chosen.size());
	editSelectedHead_->setVisible(any);
	editSettings_->setVisible(any);
	if (!any)
		return;
	const QuickAction a = editLayout_.chosen[size_t(editSelected_)];
	const QuickActionInfo &info = quickActionInfo(a);
	editSelectedHead_->setText(T("Actions.Selected").arg(T(info.labelKey)));
	bool first = true;
	auto add = [this, &first](const QString &label, QWidget *control) {
		editSettingsLayout_->addWidget(settingsRow(editSettings_, label, control, first));
		first = false;
	};
	const QStringList scenes = sceneNames_;
	if (a == QuickAction::RunAd) {
		QComboBox *length = makeCombo(editSettings_, T("Actions.Ad.Length"));
		for (const int s : {30, 60, 90, 120, 150, 180})
			length->addItem(
				s < 60 ? T("Actions.Ad.Seconds").arg(s)
				       : (s % 60 == 0 ? countText(s / 60, "Actions.Ad.OneMinute", "Actions.Ad.Minutes")
						      : T("Actions.Ad.MinutesSeconds").arg(s / 60).arg(s % 60)),
				s);
		length->setCurrentIndex(qMax(0, length->findData(editLayout_.ad.lengthSeconds)));
		connect(length, &QComboBox::activated, this, [this, length](int i) {
			editLayout_.ad.lengthSeconds = length->itemData(i).toInt();
			refreshActionsEditor();
		});
		add(T("Actions.Ad.Length"), length);
		QComboBox *before = makeCombo(editSettings_, T("Actions.Ad.Before"));
		before->addItem(T("Actions.Ad.Stay"), QString());
		for (const QString &s : scenes)
			before->addItem(T("Actions.Ad.SwitchTo").arg(s), s);
		before->setCurrentIndex(qMax(0, before->findData(QString::fromStdString(editLayout_.ad.beforeScene))));
		connect(before, &QComboBox::activated, this, [this, before](int i) {
			editLayout_.ad.beforeScene = before->itemData(i).toString().toStdString();
			refreshActionSettings();
		});
		add(T("Actions.Ad.Before"), before);
		if (!editLayout_.ad.beforeScene.empty()) {
			QComboBox *after = makeCombo(editSettings_, T("Actions.Ad.After"));
			after->addItem(T("Actions.Ad.Back"), true);
			after->addItem(T("Actions.Ad.StayThere"), false);
			after->setCurrentIndex(editLayout_.ad.backAfter ? 0 : 1);
			connect(after, &QComboBox::activated, this,
				[this, after](int i) { editLayout_.ad.backAfter = after->itemData(i).toBool(); });
			add(T("Actions.Ad.After"), after);
		}
	} else if (a == QuickAction::Clip) {
		auto *sw = new Switch(editSettings_);
		sw->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			      colors_.focus);
		sw->setChecked(editLayout_.clip.alsoMarker);
		sw->setAccessibleName(T("Actions.Clip.Marker"));
		connect(sw, &Switch::clicked, this, [this](bool on) { editLayout_.clip.alsoMarker = on; });
		add(T("Actions.Clip.Marker"), sw);
	} else if (a == QuickAction::Brb) {
		QComboBox *scene = makeCombo(editSettings_, T("Actions.Brb.Scene"));
		scene->addItem(T("Actions.Brb.Auto"), QString());
		for (const QString &s : scenes)
			scene->addItem(s, s);
		scene->setCurrentIndex(qMax(0, scene->findData(QString::fromStdString(editLayout_.brbScene))));
		connect(scene, &QComboBox::activated, this,
			[this, scene](int i) { editLayout_.brbScene = scene->itemData(i).toString().toStdString(); });
		add(T("Actions.Brb.Scene"), scene);
	}
	// Polls, predictions and the giveaway start with what is set here (the
	// same limits as Twitch and BluFox).
	auto field = [this](const QString &name, const QString &text, int max, const QString &placeholder) {
		auto *e = new QLineEdit(text, editSettings_);
		e->setObjectName(QStringLiteral("dockField"));
		e->setAccessibleName(name);
		e->setMaxLength(max);
		e->setPlaceholderText(placeholder);
		e->setMinimumWidth(170);
		return e;
	};
	auto seconds = [this](const QString &name, int current, std::initializer_list<int> values) {
		QComboBox *c = makeCombo(editSettings_, name);
		for (const int v : values)
			c->addItem(v < 60 ? T("Actions.Ad.Seconds").arg(v)
					  : countText(v / 60, "Actions.Ad.OneMinute", "Actions.Ad.Minutes"),
				   v);
		int at = c->findData(current);
		if (at < 0) {
			c->addItem(T("Actions.Ad.Seconds").arg(current), current);
			at = c->count() - 1;
		}
		c->setCurrentIndex(at);
		return c;
	};
	if (a == QuickAction::StartPoll) {
		QLineEdit *title = field(T("Actions.Poll.Question"), QString::fromStdString(editLayout_.poll.title),
					 kPollTitleMax, T("Actions.Poll.QuestionHint"));
		connect(title, &QLineEdit::textEdited, this,
			[this](const QString &t) { editLayout_.poll.title = cutText(t.toStdString(), kPollTitleMax); });
		add(T("Actions.Poll.Question"), title);
		QLineEdit *choices = field(T("Actions.Poll.Choices"),
					   QString::fromStdString(joinChoices(editLayout_.poll.choices)), 140,
					   T("Actions.Poll.ChoicesHint"));
		connect(choices, &QLineEdit::textEdited, this, [this](const QString &t) {
			editLayout_.poll.choices = splitChoices(t.toStdString(), kPollChoicesMax, kChoiceMax);
		});
		add(T("Actions.Poll.Choices"), choices);
		QComboBox *length = seconds(T("Actions.Poll.Length"), editLayout_.poll.seconds, {60, 120, 300, 600});
		connect(length, &QComboBox::activated, this,
			[this, length](int i) { editLayout_.poll.seconds = length->itemData(i).toInt(); });
		add(T("Actions.Poll.Length"), length);
	} else if (a == QuickAction::Prediction) {
		QLineEdit *title = field(T("Actions.Poll.Question"),
					 QString::fromStdString(editLayout_.prediction.title), kPredictionTitleMax,
					 T("Actions.Prediction.QuestionHint"));
		connect(title, &QLineEdit::textEdited, this, [this](const QString &t) {
			editLayout_.prediction.title = cutText(t.toStdString(), kPredictionTitleMax);
		});
		add(T("Actions.Poll.Question"), title);
		QLineEdit *outcomes = field(T("Actions.Prediction.Outcomes"),
					    QString::fromStdString(joinChoices(editLayout_.prediction.outcomes)), 280,
					    T("Actions.Prediction.OutcomesHint"));
		connect(outcomes, &QLineEdit::textEdited, this, [this](const QString &t) {
			editLayout_.prediction.outcomes =
				splitChoices(t.toStdString(), kPredictionOutcomesMax, kChoiceMax);
		});
		add(T("Actions.Prediction.Outcomes"), outcomes);
		QComboBox *window =
			seconds(T("Actions.Prediction.Window"), editLayout_.prediction.seconds, {60, 120, 300, 600});
		connect(window, &QComboBox::activated, this,
			[this, window](int i) { editLayout_.prediction.seconds = window->itemData(i).toInt(); });
		add(T("Actions.Prediction.Window"), window);
	} else if (a == QuickAction::Giveaway) {
		QLineEdit *prize = field(T("Actions.Giveaway.Prize"),
					 QString::fromStdString(editLayout_.giveaway.prize), kGiveawayPrizeMax,
					 T("Actions.Giveaway.PrizeHint"));
		connect(prize, &QLineEdit::textEdited, this, [this](const QString &t) {
			editLayout_.giveaway.prize = cutText(t.toStdString(), kGiveawayPrizeMax);
		});
		add(T("Actions.Giveaway.Prize"), prize);
		QLineEdit *keyword = field(T("Actions.Giveaway.Keyword"),
					   QString::fromStdString(editLayout_.giveaway.keyword), kGiveawayKeywordMax,
					   QStringLiteral("!join"));
		connect(keyword, &QLineEdit::textEdited, this, [this](const QString &t) {
			editLayout_.giveaway.keyword = cutText(t.toStdString(), kGiveawayKeywordMax);
		});
		add(T("Actions.Giveaway.Keyword"), keyword);
		QComboBox *open = makeCombo(editSettings_, T("Actions.Giveaway.Open"));
		open->addItem(T("Actions.Giveaway.UntilEnded"), 0);
		for (const int m : {1, 2, 5, 10, 15, 30, 60})
			open->addItem(countText(m, "Actions.Ad.OneMinute", "Actions.Ad.Minutes"), m);
		open->setCurrentIndex(qMax(0, open->findData(editLayout_.giveaway.minutes)));
		connect(open, &QComboBox::activated, this,
			[this, open](int i) { editLayout_.giveaway.minutes = open->itemData(i).toInt(); });
		add(T("Actions.Giveaway.Open"), open);
		QComboBox *winners = makeCombo(editSettings_, T("Actions.Giveaway.Winners"));
		for (int n = 1; n <= 10; ++n)
			winners->addItem(QString::number(n), n);
		winners->setCurrentIndex(qMax(0, winners->findData(editLayout_.giveaway.winners)));
		connect(winners, &QComboBox::activated, this,
			[this, winners](int i) { editLayout_.giveaway.winners = winners->itemData(i).toInt(); });
		add(T("Actions.Giveaway.Winners"), winners);
		QComboBox *who = makeCombo(editSettings_, T("Actions.Giveaway.Who"));
		who->addItem(T("Actions.Giveaway.Everyone"), int(GiveawayWho::Everyone));
		who->addItem(T("Actions.Giveaway.Followers"), int(GiveawayWho::Followers));
		who->addItem(T("Actions.Giveaway.Subs"), int(GiveawayWho::Subs));
		who->setCurrentIndex(qMax(0, who->findData(int(editLayout_.giveaway.who))));
		connect(who, &QComboBox::activated, this,
			[this, who](int i) { editLayout_.giveaway.who = GiveawayWho(who->itemData(i).toInt()); });
		add(T("Actions.Giveaway.Who"), who);
	} else if (a == QuickAction::GoalPlusOne) {
		const QVector<GoalOverlay> &goals = LiveService::instance().goalOverlays();
		LiveService::instance().refreshGoalOverlays();
		if (goals.isEmpty()) {
			add(T("Actions.Goal.Which"), makeLabel(T("Actions.Goal.NoneYet"), "hint", editSettings_, true));
		} else {
			QComboBox *goal = makeCombo(editSettings_, T("Actions.Goal.Which"));
			for (const GoalOverlay &g : goals)
				goal->addItem(g.name.isEmpty() ? T("Actions.Goal.Unnamed") : g.name, g.id);
			const int at = goal->findData(QString::fromStdString(editLayout_.goalOverlay));
			goal->setCurrentIndex(qMax(0, at));
			if (at < 0)
				editLayout_.goalOverlay = goals.front().id.toStdString();
			connect(goal, &QComboBox::activated, this, [this, goal](int i) {
				editLayout_.goalOverlay = goal->itemData(i).toString().toStdString();
			});
			add(T("Actions.Goal.Which"), goal);
		}
	} else if (a == QuickAction::Raid) {
		QLineEdit *login = field(T("Actions.Raid.Channel"), QString::fromStdString(editLayout_.raidLogin), 26,
					 T("Actions.Raid.ChannelHint"));
		connect(login, &QLineEdit::textEdited, this,
			[this](const QString &t) { editLayout_.raidLogin = cleanTwitchLogin(t.toStdString()); });
		add(T("Actions.Raid.Channel"), login);
	}
	// The hotkey is OBS's own: set in OBS → Settings → Hotkeys.
	const QString hk = QuickRunner::instance().hotkeyText(a);
	auto *hotkey = new QPushButton(hk.isEmpty() ? T("Actions.Hotkey.Set") : hk, editSettings_);
	hotkey->setObjectName(QStringLiteral("sectionLink"));
	hotkey->setCursor(Qt::PointingHandCursor);
	hotkey->setFocusPolicy(Qt::StrongFocus);
	keyboardFocusRing(hotkey);
	describe(hotkey, T("Actions.Hotkey"), T("Actions.Hotkey.Tip"));
	connect(hotkey, &QPushButton::clicked, this, [] { openObsSettings(); });
	add(T("Actions.Hotkey"), hotkey);
	// Moving and removing, also without a mouse.
	auto *moves = new QWidget(editSettings_);
	auto *ml = new QHBoxLayout(moves);
	ml->setContentsMargins(0, 0, 0, 0);
	ml->setSpacing(2);
	QToolButton *left = makeIconButton(QStringLiteral("chevl"), T("Actions.MoveEarlier"), moves, 28);
	QToolButton *right = makeIconButton(QStringLiteral("chevr"), T("Actions.MoveLater"), moves, 28);
	QToolButton *remove = makeIconButton(QStringLiteral("trash"), T("Actions.Remove"), moves, 28);
	setIconButtonIcon(left, QStringLiteral("chevl"), colors_.text2, 14);
	setIconButtonIcon(right, QStringLiteral("chevr"), colors_.text2, 14);
	setIconButtonIcon(remove, QStringLiteral("trash"), colors_.bad, 14);
	left->setEnabled(editSelected_ > 0);
	right->setEnabled(editSelected_ < int(editLayout_.chosen.size()) - 1);
	connect(left, &QToolButton::clicked, this, [this] {
		if (moveQuickAction(editLayout_, editSelected_, editSelected_ - 1))
			--editSelected_;
		refreshActionsEditor();
	});
	connect(right, &QToolButton::clicked, this, [this] {
		if (moveQuickAction(editLayout_, editSelected_, editSelected_ + 1))
			++editSelected_;
		refreshActionsEditor();
	});
	connect(remove, &QToolButton::clicked, this, [this, a] {
		removeQuickAction(editLayout_, a);
		editSelected_ = qMin(editSelected_, int(editLayout_.chosen.size()) - 1);
		refreshActionsEditor();
	});
	ml->addWidget(left);
	ml->addWidget(right);
	ml->addWidget(remove);
	add(T("Actions.Place").arg(editSelected_ + 1), moves);
}

bool BluFoxDock::eventFilter(QObject *watched, QEvent *event)
{
	// Dragging a tile of the quick action editor to a new place.
	auto *tile = qobject_cast<ActionTile *>(watched);
	if (tile && tile != editAdd_ && tile->parentWidget() == editGrid_) {
		if (event->type() == QEvent::MouseButtonPress) {
			auto *me = static_cast<QMouseEvent *>(event);
			dragStart_ = me->position().toPoint();
			dragIndex_ = tile->property("index").toInt();
		} else if (event->type() == QEvent::MouseMove && dragIndex_ >= 0) {
			auto *me = static_cast<QMouseEvent *>(event);
			if ((me->buttons() & Qt::LeftButton) &&
			    (me->position().toPoint() - dragStart_).manhattanLength() >=
				    QApplication::startDragDistance()) {
				auto *drag = new QDrag(tile);
				auto *mime = new QMimeData();
				mime->setData(QString::fromLatin1(kActionMime), QByteArray::number(dragIndex_));
				drag->setMimeData(mime);
				drag->setPixmap(tile->grab());
				drag->setHotSpot(dragStart_);
				dragIndex_ = -1;
				drag->exec(Qt::MoveAction);
				return true;
			}
		} else if (event->type() == QEvent::KeyPress) {
			// Alt+arrows move the tile, Delete removes it.
			auto *ke = static_cast<QKeyEvent *>(event);
			const int i = tile->property("index").toInt();
			if (ke->modifiers() & Qt::AltModifier &&
			    (ke->key() == Qt::Key_Left || ke->key() == Qt::Key_Right)) {
				const int to = i + (ke->key() == Qt::Key_Left ? -1 : 1);
				if (moveQuickAction(editLayout_, i, to)) {
					editSelected_ = to;
					refreshActionsEditor();
					editTiles_[size_t(to)]->setFocus(Qt::TabFocusReason);
				}
				return true;
			}
			if (ke->key() == Qt::Key_Delete && i >= 0 && i < int(editLayout_.chosen.size())) {
				removeQuickAction(editLayout_, editLayout_.chosen[size_t(i)]);
				editSelected_ = qMin(i, int(editLayout_.chosen.size()) - 1);
				refreshActionsEditor();
				return true;
			}
		}
	}
	if (watched == editGrid_) {
		if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
			auto *de = static_cast<QDropEvent *>(event);
			if (de->mimeData()->hasFormat(QString::fromLatin1(kActionMime))) {
				de->acceptProposedAction();
				return true;
			}
		} else if (event->type() == QEvent::Drop) {
			auto *de = static_cast<QDropEvent *>(event);
			const int from = de->mimeData()->data(QString::fromLatin1(kActionMime)).toInt();
			int to = -1;
			const QPoint at = de->position().toPoint();
			for (ActionTile *t : editTiles_)
				if (t->geometry().contains(at))
					to = t->property("index").toInt();
			if (to < 0 && editAdd_->geometry().contains(at))
				to = int(editLayout_.chosen.size()) - 1;
			if (to >= 0 && moveQuickAction(editLayout_, from, to)) {
				editSelected_ = to;
				refreshActionsEditor();
			}
			de->acceptProposedAction();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

// --- stream info ------------------------------------------------------------------

QWidget *BluFoxDock::buildStreamInfoSheet()
{
	QVBoxLayout *body = nullptr;
	QWidget *footer = nullptr;
	QWidget *page = sheetFrame(T("Info.Title"), QStringLiteral(" "), &body, &footer);
	// The line under the title says where the changes go (set when it opens).
	infoSub_ = page->findChild<QLabel *>(QStringLiteral("pageNote"));
	body->addWidget(new SectionHead(T("Info.TitleLabel"), page));
	infoTitle_ = new QLineEdit(page);
	infoTitle_->setObjectName(QStringLiteral("dockField"));
	infoTitle_->setMaxLength(kTitleMax);
	infoTitle_->setAccessibleName(T("Info.TitleLabel"));
	body->addWidget(infoTitle_);
	infoTitleCount_ = makeLabel(QString(), "hint", page);
	infoTitleCount_->setAlignment(Qt::AlignRight);
	connect(infoTitle_, &QLineEdit::textChanged, this, [this](const QString &t) {
		infoTitleCount_->setText(T("Info.Count").arg(t.size()).arg(kTitleMax));
		refreshInfoButton();
	});
	body->addWidget(infoTitleCount_);

	body->addWidget(new SectionHead(T("Info.Category"), page));
	infoSearch_ = new QLineEdit(page);
	infoSearch_->setObjectName(QStringLiteral("dockField"));
	infoSearch_->setPlaceholderText(T("Info.Search"));
	infoSearch_->setAccessibleName(T("Info.Search"));
	infoSearch_->setClearButtonEnabled(true);
	infoSearchIcon_ = infoSearch_->addAction(QIcon(), QLineEdit::LeadingPosition);
	body->addWidget(infoSearch_);
	infoSearchState_ = makeLabel(QString(), "hint", page, true);
	infoSearchState_->hide();
	body->addWidget(infoSearchState_);
	infoSearchTimer_.setSingleShot(true);
	infoSearchTimer_.setInterval(250);
	connect(infoSearch_, &QLineEdit::textEdited, this, [this] { infoSearchTimer_.start(); });
	// Enter takes the first result.
	connect(infoSearch_, &QLineEdit::returnPressed, this, [this] {
		if (auto *first = infoResults_->findChild<QPushButton *>(QStringLiteral("categoryResult"));
		    first && infoResults_->isVisible())
			first->click();
	});
	connect(&infoSearchTimer_, &QTimer::timeout, this, [this] {
		const QString query = infoSearch_->text().trimmed();
		const int seq = ++infoSearchSeq_;
		if (query.size() < 2) {
			clearLayout(infoResultsLayout_);
			infoResults_->hide();
			infoSearchState_->setVisible(!query.isEmpty());
			infoSearchState_->setText(T("Info.SearchTwo"));
			infoCategory_->setVisible(!infoCategoryId_.isEmpty());
			return;
		}
		infoSearchState_->setText(T("Info.Searching"));
		infoSearchState_->show();
		LiveService::instance().searchCategories(
			query, this, [this, seq](const QVector<CategoryResult> &results) {
				if (seq != infoSearchSeq_)
					return; // an older search; a newer one is on its way
				showCategoryResults(results);
			});
	});
	infoResults_ = makeCard(page, &infoResultsLayout_, 6, 6);
	infoResultsLayout_->setSpacing(2);
	infoResults_->hide();
	body->addWidget(infoResults_);
	infoCategory_ = new QFrame(page);
	infoCategory_->setObjectName(QStringLiteral("card"));
	auto *cr = new QHBoxLayout(infoCategory_);
	cr->setContentsMargins(10, 8, 10, 8);
	cr->setSpacing(12);
	infoCategoryArt_ = new QLabel(infoCategory_);
	infoCategoryArt_->setFixedSize(36, 48);
	cr->addWidget(infoCategoryArt_);
	auto *cn = new QVBoxLayout();
	cn->setSpacing(1);
	infoCategoryName_ = makeLabel(QString(), "eventTitle", infoCategory_);
	infoCategoryNote_ = makeLabel(QString(), "eventDetail", infoCategory_, true);
	cn->addWidget(infoCategoryName_);
	cn->addWidget(infoCategoryNote_);
	cr->addLayout(cn, 1);
	body->addWidget(infoCategory_);

	body->addWidget(new SectionHead(T("Info.Tags"), page));
	infoTags_ = new QWidget(page);
	auto *tl = new QHBoxLayout(infoTags_);
	tl->setContentsMargins(0, 0, 0, 0);
	tl->setSpacing(6);
	body->addWidget(infoTags_);
	infoTagEdit_ = new QLineEdit(page);
	infoTagEdit_->setObjectName(QStringLiteral("dockField"));
	infoTagEdit_->setPlaceholderText(T("Info.TagPlaceholder"));
	infoTagEdit_->setAccessibleName(T("Info.AddTag"));
	infoTagEdit_->setMaxLength(kTagMax);
	infoTagEdit_->hide();
	connect(infoTagEdit_, &QLineEdit::returnPressed, this, [this] {
		const QString tag = cleanTag(infoTagEdit_->text());
		bool known = false;
		for (const QString &t : infoTagList_)
			known = known || t.compare(tag, Qt::CaseInsensitive) == 0;
		if (!tag.isEmpty() && !known && infoTagList_.size() < kTagsMax) {
			infoTagList_ << tag;
			infoTagsChanged_ = true;
		}
		infoTagEdit_->clear();
		infoTagEdit_->hide();
		refreshInfoTags();
		refreshInfoButton();
	});
	body->addWidget(infoTagEdit_);
	infoTagsNote_ = makeLabel(T("Info.TagsNote"), "hint", page, true);
	body->addWidget(infoTagsNote_);

	body->addWidget(new SectionHead(T("Info.UpdateOn"), page));
	auto *platforms = new QWidget(page);
	auto *pl = new QHBoxLayout(platforms);
	pl->setContentsMargins(0, 0, 0, 0);
	pl->setSpacing(8);
	for (const Platform p : {Platform::Twitch, Platform::YouTube, Platform::Kick}) {
		auto *b = new QPushButton(platformName(p), platforms);
		b->setObjectName(QStringLiteral("platformToggle"));
		b->setCheckable(true);
		b->setCursor(Qt::PointingHandCursor);
		b->setIcon(platformIcon(p));
		b->setIconSize(QSize(18, 18));
		b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		keyboardFocusRing(b);
		connect(b, &QPushButton::toggled, this, [this] { refreshInfoButton(); });
		pl->addWidget(b, 1);
		infoPlatforms_.push_back({QString::fromUtf8(platformInfo(p).id), b});
	}
	body->addWidget(platforms);
	infoPlatformsNote_ = makeLabel(QString(), "hint", page, true);
	body->addWidget(infoPlatformsNote_);

	auto *fl = static_cast<QHBoxLayout *>(footer->layout());
	QPushButton *cancel = makeButton(T("Common.Cancel"), "quiet", 38, footer);
	connect(cancel, &QPushButton::clicked, this, [this] { showSheet(Sheet::None); });
	infoUpdate_ = makeButton(T("Info.UpdateTwitch"), "primary", 40, footer);
	connect(infoUpdate_, &QPushButton::clicked, this, [this] {
		const ChannelSummary &s = BluFoxApi::instance().summary();
		LiveService &live = LiveService::instance();
		StreamInfoUpdate u;
		const QString title = infoTitle_->text().simplified();
		if (title != s.title.simplified())
			u.title = title;
		if (infoCategoryId_ != s.categoryId)
			u.categoryId = infoCategoryId_;
		u.tags = infoTagList_;
		u.tagsChanged = infoTagsChanged_;
		if (!live.supports(LiveFeature::StreamInfo)) {
			// An older BluFox: only the title, on Twitch.
			if (!u.title.isEmpty())
				BluFoxApi::instance().setTitle(u.title);
			showSheet(Sheet::None);
			return;
		}
		for (const auto &p : infoPlatforms_)
			if (p.second->isVisible() && p.second->isEnabled() && p.second->isChecked())
				u.platforms << p.first;
		live.updateStreamInfo(u);
		showSheet(Sheet::None);
	});
	fl->addWidget(cancel);
	fl->addStretch(1);
	fl->addWidget(infoUpdate_);
	return page;
}

void BluFoxDock::showCategoryResults(const QVector<CategoryResult> &results)
{
	clearLayout(infoResultsLayout_);
	for (const CategoryResult &r : results.mid(0, 8)) {
		auto *b = new QPushButton(infoResults_);
		b->setObjectName(QStringLiteral("categoryResult"));
		b->setCheckable(true);
		b->setChecked(r.id == infoCategoryId_);
		b->setCursor(Qt::PointingHandCursor);
		keyboardFocusRing(b);
		b->setMinimumHeight(60);
		auto *l = new QHBoxLayout(b);
		l->setContentsMargins(8, 6, 10, 6);
		l->setSpacing(12);
		auto *art = new QLabel(b);
		art->setFixedSize(36, 48);
		art->setPixmap(boxArtPixmap(LiveService::instance().boxArt(r.boxArtUrl), r.name, 36,
					    devicePixelRatioF(), colors_));
		art->setProperty("boxArt", r.boxArtUrl);
		art->setProperty("name", r.name);
		l->addWidget(art);
		auto *t = new QVBoxLayout();
		t->setSpacing(1);
		t->addWidget(makeLabel(r.name, "eventTitle", b));
		// Only when BluFox knows it (it doesn't ask Twitch for every category).
		if (r.viewers >= 0)
			t->addWidget(makeLabel(T("Info.Watching").arg(formatNumber(r.viewers)), "eventDetail", b));
		l->addLayout(t, 1);
		auto *check = new QLabel(b);
		check->setPixmap(lineIcon(QStringLiteral("check"), colors_.emberText, 16, devicePixelRatioF()));
		check->setVisible(r.id == infoCategoryId_);
		l->addWidget(check);
		b->setAccessibleName(r.name);
		const QString id = r.id, name = r.name, art2 = r.boxArtUrl;
		connect(b, &QPushButton::clicked, this, [this, id, name, art2] {
			infoCategoryId_ = id;
			infoCategoryArtUrl_ = art2;
			infoCategoryName_->setText(name);
			infoCategoryArt_->setPixmap(boxArtPixmap(LiveService::instance().boxArt(art2), name, 36,
								 devicePixelRatioF(), colors_));
			infoCategoryNote_->hide();
			infoCategory_->show();
			infoResults_->hide();
			infoSearchState_->hide();
			infoSearch_->clear();
			refreshInfoButton();
		});
		infoResultsLayout_->addWidget(b);
	}
	infoResults_->setVisible(!results.isEmpty());
	infoCategory_->setVisible(results.isEmpty() && !infoCategoryId_.isEmpty());
	infoSearchState_->setText(T("Info.NoResults"));
	infoSearchState_->setVisible(results.isEmpty());
}

void BluFoxDock::refreshInfoTags()
{
	auto *tl = static_cast<QHBoxLayout *>(infoTags_->layout());
	clearLayout(tl);
	const bool editable = LiveService::instance().supports(LiveFeature::StreamInfo);
	for (const QString &t : infoTagList_) {
		if (!editable) {
			tl->addWidget(makeLabel(t, "tagPill", infoTags_));
			continue;
		}
		auto *b = new QPushButton(t + QStringLiteral(" \u00d7"), infoTags_);
		b->setObjectName(QStringLiteral("tagChip"));
		b->setCursor(Qt::PointingHandCursor);
		keyboardFocusRing(b);
		b->setAccessibleName(T("Info.RemoveTag").arg(t));
		connect(b, &QPushButton::clicked, this, [this, t] {
			infoTagList_.removeAll(t);
			infoTagsChanged_ = true;
			refreshInfoTags();
			refreshInfoButton();
		});
		tl->addWidget(b);
	}
	if (editable && infoTagList_.size() < kTagsMax) {
		auto *add = new QPushButton(T("Info.AddTagShort"), infoTags_);
		add->setObjectName(QStringLiteral("tagAdd"));
		add->setCursor(Qt::PointingHandCursor);
		keyboardFocusRing(add);
		add->setAccessibleName(T("Info.AddTag"));
		connect(add, &QPushButton::clicked, this, [this] {
			infoTagEdit_->show();
			infoTagEdit_->setFocus();
		});
		tl->addWidget(add);
	}
	tl->addStretch(1);
	infoTags_->setVisible(editable || !infoTagList_.isEmpty());
}

void BluFoxDock::refreshInfoButton()
{
	if (!infoUpdate_)
		return;
	const ChannelSummary &s = BluFoxApi::instance().summary();
	const bool full = LiveService::instance().supports(LiveFeature::StreamInfo);
	const bool changed = infoTitle_->text().simplified() != s.title.simplified() ||
			     infoCategoryId_ != s.categoryId || infoTagsChanged_;
	int on = 0;
	QStringList names;
	for (const auto &p : infoPlatforms_) {
		if (p.second->isVisible() && p.second->isEnabled() && p.second->isChecked()) {
			++on;
			names << p.second->text();
		}
	}
	const bool any = full ? on > 0 : true;
	infoUpdate_->setEnabled(changed && any && !infoTitle_->text().trimmed().isEmpty());
	// "Update on Twitch" while Twitch is the only platform BluFox can change.
	if (!full)
		infoUpdate_->setText(T("Info.UpdateTwitch"));
	else if (on > 1)
		infoUpdate_->setText(T("Info.UpdateEverywhere"));
	else
		infoUpdate_->setText(
			T("Info.UpdateOnName").arg(names.isEmpty() ? QStringLiteral("Twitch") : names.front()));
}

void BluFoxDock::openStreamInfo()
{
	const ChannelSummary &s = BluFoxApi::instance().summary();
	LiveService &live = LiveService::instance();
	const bool full = live.supports(LiveFeature::StreamInfo);
	infoSearchIcon_->setIcon(lineIconSet(QStringLiteral("search"), colors_.text3));
	infoTitle_->setText(s.title);
	infoCategoryId_ = s.categoryId;
	infoCategoryArtUrl_ = s.boxArtUrl;
	infoSearch_->setVisible(full);
	infoSearch_->clear();
	infoSearchState_->hide();
	infoResults_->hide();
	infoCategoryName_->setText(s.categoryName.isEmpty() ? T("Info.NoCategory") : s.categoryName);
	infoCategoryArt_->setPixmap(
		boxArtPixmap(live.boxArt(s.boxArtUrl), s.categoryName, 36, devicePixelRatioF(), colors_));
	// An older BluFox can't change the category from here: say where it changes.
	infoCategoryNote_->setText(full ? QString() : T("Info.CategoryOnTwitch"));
	infoCategoryNote_->setVisible(!full);
	infoCategory_->setVisible(full ? !s.categoryId.isEmpty() : true);
	infoTagList_ = s.tags;
	infoTagsChanged_ = false;
	infoTagEdit_->clear();
	infoTagEdit_->hide();
	refreshInfoTags();
	infoTagsNote_->setText(full ? T("Info.TagsRules") : T("Info.TagsNote"));
	// The platforms this stream goes to. Twitch is the channel's own; YouTube
	// and Kick only where BluFox can change them (today it answers
	// not_supported for both), otherwise shown as not possible, never as a
	// toggle that does nothing.
	const std::vector<Platform> mine = streamPlatforms();
	QStringList cannot;
	for (auto &p : infoPlatforms_) {
		const Platform platform = platformFromId(p.first.toStdString());
		const bool streams = platform == Platform::Twitch ||
				     std::find(mine.begin(), mine.end(), platform) != mine.end();
		const bool possible = full ? live.infoResult(p.first) != QLatin1String("not_supported")
					   : platform == Platform::Twitch;
		p.second->setVisible(streams);
		p.second->setEnabled(possible);
		p.second->setChecked(possible);
		p.second->setToolTip(possible ? QString() : T("Info.NotPossible").arg(p.second->text()));
		p.second->setAccessibleDescription(p.second->toolTip());
		if (streams && !possible)
			cannot << p.second->text();
	}
	if (!full)
		infoPlatformsNote_->setText(T("Info.TwitchOnly"));
	else if (!cannot.isEmpty())
		infoPlatformsNote_->setText(T("Info.CannotChange").arg(joinNames(cannot)));
	infoPlatformsNote_->setVisible(!full || !cannot.isEmpty());
	if (infoSub_)
		infoSub_->setText(full ? T("Info.SubTwitch") : T("Info.SubTitleOnly"));
	infoTitleCount_->setText(T("Info.Count").arg(s.title.size()).arg(kTitleMax));
	refreshInfoButton();
	showSheet(Sheet::StreamInfo);
	infoTitle_->setFocus();
	infoTitle_->selectAll();
}

// --- stream health -------------------------------------------------------------------

QWidget *BluFoxDock::buildHealthSheet()
{
	QVBoxLayout *body = nullptr;
	QWidget *page = sheetFrame(T("Health.Title"), QString(), &body, nullptr);
	QVBoxLayout *bars = nullptr;
	QFrame *card = makeCard(page, &bars, 14, 8);
	healthBars_ = bars;
	body->addWidget(card);
	dropAdvice_ = makeLabel(QString(), "adviceCard", page, true);
	dropAdvice_->hide();
	body->addWidget(dropAdvice_);
	healthPlatformsHead_ = new SectionHead(T("Health.Platforms"), page);
	body->addWidget(healthPlatformsHead_);
	healthPlatforms_ = new QVBoxLayout();
	healthPlatforms_->setSpacing(0);
	body->addLayout(healthPlatforms_);
	QVBoxLayout *details = nullptr;
	QFrame *detailsCard = makeCard(page, &details, 14, 10);
	details->setSpacing(10);
	auto detail = [detailsCard, details](const QString &key, QLabel **value) {
		auto *w = new QWidget(detailsCard);
		auto *row = new QHBoxLayout(w);
		row->setContentsMargins(0, 0, 0, 0);
		row->addWidget(makeLabel(key, "detailKey", w));
		row->addStretch(1);
		*value = makeLabel(QString(), "detailValue", w);
		row->addWidget(*value);
		details->addWidget(w);
		return w;
	};
	detail(T("Dock.Details.Chat"), &chatValue_);
	detail(T("Dock.Details.NextAd"), &adValue_);
	detail(T("Dock.Details.Raid"), &raidValue_);
	detailsCard->setObjectName(QStringLiteral("card"));
	detailsCard->setProperty("details", true);
	body->addWidget(detailsCard);
	auto *audioHead = new SectionHead(T("Health.Audio"), page);
	audioHead->setObjectName(QStringLiteral("audioHead"));
	body->addWidget(audioHead);
	mixerCard_ = makeCard(page, &mixerLayout_, 14, 6);
	body->addWidget(mixerCard_);
	return page;
}

void BluFoxDock::refreshHealthSheet(const QVector<OutputStatus> &statuses)
{
	clearLayout(healthBars_);
	std::vector<OutputLoad> loads;
	QString advice;
	double worst = 0.0;
	int sending = 0;
	for (const OutputStatus &s : statuses) {
		if (!running(s.state))
			continue;
		const QString key = s.isMain ? QStringLiteral("__main__") : s.id;
		const auto it = sentKbps_.find(key);
		const int kbps = it == sentKbps_.end() ? -1 : it->second;
		if (kbps > 0)
			sending += kbps;
		const QString name = s.isMain && s.platform == Platform::Custom ? T("Main.Name") : s.name;
		const int wanted = qMax(1, s.video.bitrateKbps + s.audioKbps);
		const QString left = kbps >= 0 ? T("Health.Sending").arg(name, formatNumber(kbps)) : name;
		const QString right = T("Health.Dropped").arg(formatNumber(s.droppedFrames));
		const int pct = kbps >= 0 ? kbps * 100 / wanted : 100;
		OutputHealthInput in;
		in.kbps = kbps;
		in.wantedKbps = s.video.bitrateKbps;
		in.droppedRecent = s.drops.cause == DropCause::Network ? qMax(1, s.droppedFrames) : 0;
		in.totalRecent = s.totalFrames;
		in.congestion = s.congestion;
		in.reconnecting = s.state == OutputState::Reconnecting;
		const HealthTone tone = outputHealth(in);
		healthBars_->addWidget(
			barRow(healthBars_->parentWidget(), left, right, pct, tone == HealthTone::Ok ? "" : "warn"));
		if (s.drops.cause != DropCause::None && s.drops.percent > worst) {
			worst = s.drops.percent;
			const QString p = QString::number(s.drops.percent, 'f', 1);
			switch (s.drops.cause) {
			case DropCause::Network:
				advice = T("Drops.Network").arg(p, s.name);
				break;
			case DropCause::Encoder:
				advice = s.hardwareEncoder ? T("Drops.EncoderHardware").arg(p)
							   : T("Drops.EncoderSoftware").arg(p);
				break;
			case DropCause::Render:
				advice = T("Drops.Render").arg(p);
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
	}
	if (cpu_ >= 0.0)
		healthBars_->addWidget(barRow(healthBars_->parentWidget(), T("Health.Cpu"),
					      T("Health.Percent").arg(qRound(cpu_)), qRound(cpu_),
					      cpuHealth(cpu_) == HealthTone::Ok ? "" : "warn"));
	const int upload = Config::instance().uploadKbps;
	if (upload > 0) {
		const UploadFigure fig = uploadFigure(loads);
		const int used = sending > 0 ? sending : fig.kbps;
		const int left = qMax(0, upload - used);
		healthBars_->addWidget(barRow(healthBars_->parentWidget(), T("Health.UploadLeft"),
					      T("Health.Mbps").arg(QString::number(left / 1000.0, 'f', 0)),
					      left * 100 / qMax(1, upload),
					      left * 100 / qMax(1, upload) < 15 ? "warn" : ""));
	}
	dropAdvice_->setText(advice);
	dropAdvice_->setVisible(!advice.isEmpty());

	const BluFoxApi &api = BluFoxApi::instance();
	const ChannelSummary &s = api.summary();
	const bool known = api.isSignedIn() && s.valid;
	chatValue_->parentWidget()->setVisible(known && s.chatPerMinute >= 0);
	chatValue_->setText(T("Dock.Details.ChatRate").arg(formatNumber(qMax(0, s.chatPerMinute))));
	QString ad;
	if (known && s.nextAdAt.isValid()) {
		const qint64 secs = QDateTime::currentDateTimeUtc().secsTo(s.nextAdAt);
		ad = secs > 0 ? T("Dock.Details.InMinutes").arg((secs + 59) / 60) : T("Dock.AdNow");
	}
	adValue_->parentWidget()->setVisible(!ad.isEmpty());
	adValue_->setText(ad);
	raidValue_->parentWidget()->setVisible(known && s.lastRaid.has_value());
	if (known && s.lastRaid)
		raidValue_->setText(
			s.lastRaid->from.isEmpty()
				? T("Dock.Details.RaidAnonymous").arg(formatNumber(s.lastRaid->viewers))
				: T("Dock.Details.RaidFrom").arg(s.lastRaid->from, formatNumber(s.lastRaid->viewers)));

	// The mixer: OBS's audio with live meters, rebuilt only when the list changes.
	const QVector<obsctl::AudioInfo> audio = obsctl::audioSources();
	QStringList names;
	for (const obsctl::AudioInfo &a : audio)
		names << a.name;
	if (names != mixerNames_) {
		mixerNames_ = names;
		clearLayout(mixerLayout_);
		meterWidgets_.clear();
		muteButtons_.clear();
		for (const obsctl::AudioInfo &a : audio) {
			auto *row = new QWidget(mixerCard_);
			auto *rl = new QHBoxLayout(row);
			rl->setContentsMargins(0, 6, 0, 6);
			rl->setSpacing(10);
			auto *icon = new QLabel(row);
			icon->setFixedSize(15, 15);
			icon->setPixmap(lineIcon(a.icon, colors_.text3, 15, devicePixelRatioF()));
			rl->addWidget(icon);
			auto *name = makeLabel(a.name, "overlayName", row);
			name->setFixedWidth(84);
			rl->addWidget(name);
			auto *meter = new MicMeter(row);
			meter->setColors(colors_.ok, colors_.warn, colors_.bad, colors_.line);
			OBSSourceAutoRelease src = obsctl::audioSourceByName(a.name);
			meter->setSource(src);
			rl->addWidget(meter, 1);
			QToolButton *mute = makeIconButton(
				a.muted ? QStringLiteral("volx") : QStringLiteral("volume"),
				a.muted ? T("Health.Unmute").arg(a.name) : T("Health.Mute").arg(a.name), row, 28);
			setIconButtonIcon(mute, a.muted ? QStringLiteral("volx") : QStringLiteral("volume"),
					  a.muted ? colors_.bad : colors_.text3, 14);
			const QString sourceName = a.name;
			const bool muted = a.muted;
			connect(mute, &QToolButton::clicked, this, [this, sourceName, muted] {
				obsctl::setMuted(sourceName, !muted);
				mixerNames_.clear();
				refreshHealthSheet(OutputManager::instance().statuses());
			});
			rl->addWidget(mute);
			mixerLayout_->addWidget(row);
			meterWidgets_.push_back(meter);
			muteButtons_.push_back(mute);
		}
	}
	mixerCard_->setVisible(!audio.isEmpty());
	if (auto *head = healthSheet_->findChild<SectionHead *>(QStringLiteral("audioHead")))
		head->setVisible(!audio.isEmpty());
	QWidget *details = chatValue_->parentWidget()->parentWidget();
	details->setVisible(!chatValue_->parentWidget()->isHidden() || !adValue_->parentWidget()->isHidden() ||
			    !raidValue_->parentWidget()->isHidden());
}

// --- recording and replays -----------------------------------------------------------

QWidget *BluFoxDock::buildRecordingSheet()
{
	QVBoxLayout *body = nullptr;
	QWidget *footer = nullptr;
	QWidget *page = sheetFrame(T("Recording.Title"), QString(), &body, &footer);
	QVBoxLayout *rc = nullptr;
	QFrame *rec = makeCard(page, &rc, 14, 12);
	rc->setSpacing(4);
	auto *top = new QHBoxLayout();
	top->setSpacing(10);
	recDot_ = new QLabel(rec);
	recDot_->setFixedSize(14, 14);
	top->addWidget(recDot_, 0, Qt::AlignVCenter);
	recTime_ = makeLabel(QString(), "recTime", rec);
	top->addWidget(recTime_, 1);
	recToggle_ = makeButton(QString(), "quiet", 34, rec);
	recToggle_->setProperty("tone", QStringLiteral("text"));
	connect(recToggle_, &QPushButton::clicked, this, [this] {
		if (obsctl::recording())
			obsctl::stopRecording();
		else
			obsctl::startRecording();
		QTimer::singleShot(300, this, &BluFoxDock::refreshRecordingSheet);
	});
	top->addWidget(recToggle_);
	rc->addLayout(top);
	recSub_ = makeLabel(QString(), "detailKey", rec, true);
	rc->addWidget(recSub_);
	body->addWidget(rec);

	QVBoxLayout *bc = nullptr;
	QFrame *buffer = makeCard(page, &bc, 14, 12);
	bc->setSpacing(8);
	auto *bt = new QHBoxLayout();
	bt->addWidget(makeLabel(T("Recording.ReplayBuffer"), "cardTitle", buffer), 1);
	replaySwitch_ = new Switch(buffer);
	replaySwitch_->setAccessibleName(T("Recording.ReplayBuffer"));
	connect(replaySwitch_, &Switch::clicked, this, [this](bool on) {
		if (on)
			obsctl::startReplayBuffer();
		else
			obsctl::stopReplayBuffer();
		QTimer::singleShot(400, this, &BluFoxDock::refreshRecordingSheet);
	});
	bt->addWidget(replaySwitch_);
	bc->addLayout(bt);
	replayText_ = makeLabel(QString(), "body", buffer, true);
	bc->addWidget(replayText_);
	replaySave_ = makeButton(QString(), "primary", 44, buffer, QStringLiteral("bookmark"));
	replaySave_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(replaySave_, &QPushButton::clicked, this, [] { obsctl::saveReplay(); });
	bc->addWidget(replaySave_);
	body->addWidget(buffer);

	body->addWidget(new SectionHead(T("Recording.Saved"), page));
	savedLayout_ = new QVBoxLayout();
	savedLayout_->setSpacing(0);
	body->addLayout(savedLayout_);
	savedEmpty_ = makeLabel(T("Recording.NoneSaved"), "hint", page, true);
	body->addWidget(savedEmpty_);

	// "Also make a Twitch clip when you save a replay".
	auto *fl = static_cast<QHBoxLayout *>(footer->layout());
	replayClipRow_ = new QFrame(footer);
	replayClipRow_->setObjectName(QStringLiteral("card"));
	auto *cr = new QHBoxLayout(replayClipRow_);
	cr->setContentsMargins(12, 10, 12, 10);
	cr->setSpacing(10);
	auto *ct = new QVBoxLayout();
	ct->setSpacing(1);
	ct->addWidget(makeLabel(T("Recording.AlsoClip"), "checkTitle", replayClipRow_));
	ct->addWidget(makeLabel(T("Recording.AlsoClip.Text"), "checkText", replayClipRow_));
	cr->addLayout(ct, 1);
	replayClip_ = new Switch(replayClipRow_);
	replayClip_->setAccessibleName(T("Recording.AlsoClip"));
	connect(replayClip_, &Switch::clicked, this, [](bool on) {
		Config::instance().replayAlsoClip = on;
		Config::instance().save();
	});
	cr->addWidget(replayClip_);
	fl->addWidget(replayClipRow_, 1);
	return page;
}

void BluFoxDock::refreshRecordingSheet()
{
	if (!OutputManager::instance().frontendReady())
		return;
	const bool rec = obsctl::recording();
	const qreal dpr = devicePixelRatioF();
	QPixmap dot(QSize(14, 14) * dpr);
	dot.setDevicePixelRatio(dpr);
	dot.fill(Qt::transparent);
	{
		QPainter p(&dot);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(rec ? QColor(0xff, 0x3b, 0x4a) : colors_.idle);
		p.drawEllipse(QRectF(1, 1, 12, 12));
	}
	recDot_->setPixmap(dot);
	if (rec && recordingSince_ == 0)
		recordingSince_ = QDateTime::currentMSecsSinceEpoch();
	const qint64 secs = rec && recordingSince_ > 0 ? (QDateTime::currentMSecsSinceEpoch() - recordingSince_) / 1000
						       : 0;
	recTime_->setText(rec ? QString::fromStdString(formatDuration(secs)) : T("Recording.Off"));
	recToggle_->setText(rec ? T("Recording.Stop") : T("Recording.Start"));
	describe(recToggle_, recToggle_->text());
	QStringList sub;
	const QString folder = obsctl::recordingFolder();
	if (!folder.isEmpty())
		sub << T("Recording.To").arg(QDir::toNativeSeparators(folder));
	const VideoSettings v = OutputManager::instance().mainStream().configured;
	if (v.height > 0)
		sub << qualityText(v);
	if (rec) {
		const double gb = double(obsctl::recordingBytes()) / (1024.0 * 1024.0 * 1024.0);
		sub << T("Recording.Gb").arg(gb, 0, 'f', 1);
	}
	recSub_->setText(sub.join(QStringLiteral(" \u00b7 ")));

	const bool buffer = obsctl::replayBufferActive();
	{
		const QSignalBlocker b(replaySwitch_);
		replaySwitch_->setChecked(buffer);
	}
	const int seconds = obsctl::replayBufferSeconds();
	const QString key = QuickRunner::instance().hotkeyText(QuickAction::SaveReplay);
	QString text = seconds > 0 ? T("Recording.Keeps").arg(seconds) : T("Recording.KeepsSome");
	if (buffer)
		text += QLatin1Char(' ') +
			(key.isEmpty() ? T("Recording.SaveWithButton") : T("Recording.SaveWithKey").arg(key));
	else
		text += QLatin1Char(' ') + T("Recording.TurnOn");
	replayText_->setText(text);
	replaySave_->setText(seconds > 0 ? T("Recording.SaveLast").arg(seconds) : T("Recording.SaveReplay"));
	replaySave_->setVisible(buffer);

	clearLayout(savedLayout_);
	for (const SavedReplay &r : savedReplays_) {
		auto *row = new QWidget(recordSheet_);
		auto *rl = new QHBoxLayout(row);
		rl->setContentsMargins(0, 8, 0, 8);
		rl->setSpacing(10);
		auto *icon = new QLabel(row);
		icon->setFixedSize(15, 15);
		icon->setPixmap(lineIcon(QStringLiteral("film"), colors_.text3, 15, dpr));
		rl->addWidget(icon);
		auto *name = makeLabel(QFileInfo(r.file).fileName(), "overlayName", row);
		name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		name->setToolTip(QDir::toNativeSeparators(r.file));
		rl->addWidget(name, 1);
		rl->addWidget(makeLabel(agoText(r.at), "eventWhen", row));
		savedLayout_->addWidget(row);
	}
	savedEmpty_->setVisible(savedReplays_.empty());
	const ChannelSummary &s = BluFoxApi::instance().summary();
	replayClipRow_->setVisible(BluFoxApi::instance().isSignedIn() && s.valid && s.canClip);
	{
		const QSignalBlocker b(replayClip_);
		replayClip_->setChecked(Config::instance().replayAlsoClip);
	}
}

// --- hotkeys ---------------------------------------------------------------------------

QWidget *BluFoxDock::buildHotkeysSheet()
{
	QVBoxLayout *body = nullptr;
	QWidget *page = sheetFrame(T("Hotkeys.Title"), T("Hotkeys.Sub"), &body, nullptr);
	QFrame *card = makeCard(page, &hotkeysLayout_, 14, 4);
	body->addWidget(card);
	QPushButton *open = makeButton(T("Main.OpenSettings"), "secondary", 38, page, QStringLiteral("gear"));
	connect(open, &QPushButton::clicked, this, [] { openObsSettings(); });
	body->addWidget(open, 0, Qt::AlignLeft);
	return page;
}

void BluFoxDock::refreshHotkeysSheet()
{
	clearLayout(hotkeysLayout_);
	QuickRunner &runner = QuickRunner::instance();
	bool first = true;
	std::vector<QuickAction> list = runner.layout().chosen;
	for (const QuickActionInfo &info : quickActionCatalog())
		if (std::find(list.begin(), list.end(), info.id) == list.end() &&
		    LiveService::instance().canRun(info.id))
			list.push_back(info.id);
	for (const QuickAction a : list) {
		const QString hk = runner.hotkeyText(a);
		auto *value = makeLabel(hk.isEmpty() ? T("Hotkeys.None") : hk, hk.isEmpty() ? "hint" : "keyCap",
					hotkeysLayout_->parentWidget());
		hotkeysLayout_->addWidget(
			settingsRow(hotkeysLayout_->parentWidget(), T(quickActionInfo(a).labelKey), value, first));
		first = false;
	}
}

} // namespace blufox
