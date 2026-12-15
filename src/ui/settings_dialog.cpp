// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings_dialog.hpp"
#include "i18n.hpp"
#include "wizard.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/ingest_probe.hpp"
#include "../net/update_check.hpp"
#include "../net/updater.hpp"
#include "../secrets/credential_store.hpp"

#include <QApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>

namespace blufox {

namespace {

QPointer<SettingsDialog> g_settings;

QString storeName()
{
#if defined(_WIN32)
	return T("Settings.Store.Windows");
#elif defined(__APPLE__)
	return T("Settings.Store.Mac");
#else
	return T("Settings.Store.Linux");
#endif
}

} // namespace

void SettingsDialog::showSettings(QWidget *parent, const QString &editId)
{
	if (!g_settings) {
		auto *dialog = new SettingsDialog(parent);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		g_settings = dialog;
	}
	if (!editId.isEmpty())
		g_settings->openEdit(editId);
	g_settings->show();
	g_settings->raise();
	g_settings->activateWindow();
}

QFrame *SettingsDialog::group(const QString &title, QVBoxLayout *into, QWidget **headRight, QVBoxLayout **body)
{
	auto *wrap = new QVBoxLayout();
	wrap->setSpacing(10);
	auto *head = new QHBoxLayout();
	head->setSpacing(10);
	auto *t = makeLabel(title, "groupTitle", listPage_);
	t->setAccessibleName(title);
	head->addWidget(t);
	head->addStretch(1);
	if (headRight) {
		*headRight = new QWidget(listPage_);
		auto *hr = new QHBoxLayout(*headRight);
		hr->setContentsMargins(0, 0, 0, 0);
		head->addWidget(*headRight);
	}
	wrap->addLayout(head);
	auto *frame = new QFrame(listPage_);
	frame->setObjectName(QStringLiteral("groupBody"));
	frame->setAccessibleName(title);
	*body = new QVBoxLayout(frame);
	(*body)->setContentsMargins(0, 0, 0, 0);
	(*body)->setSpacing(0);
	wrap->addWidget(frame);
	into->addLayout(wrap);
	return frame;
}

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
	setObjectName(QStringLiteral("blufoxSettings"));
	setWindowTitle(T("Settings.Title"));
	setWindowIcon(logoIcon());
	setFixedWidth(640);
	colors_ = themeColors(parent ? parent->palette() : QApplication::palette());
	setStyleSheet(dialogStyleSheet(colors_, objectName()));

	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);
	stack_ = new QStackedWidget(this);
	outer->addWidget(stack_, 1);

	// The page
	auto *scroll = new QScrollArea(stack_);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	listPage_ = new QWidget(scroll);
	scroll->setWidget(listPage_);
	auto *list = new QVBoxLayout(listPage_);
	list->setContentsMargins(24, 22, 24, 24);
	list->setSpacing(18);
	QWidget *platformsRight = nullptr;
	group(T("Settings.Platforms"), list, &platformsRight, &platformsBody_);
	addButton_ = makeButton(T("Settings.Add"), "secondary", 34, platformsRight, QStringLiteral("plus"));
	addButton_->setIcon(lineIconSet(QStringLiteral("plus"), colors_.text));
	describe(addButton_, T("Settings.Add"), T("Settings.Add.Tip"));
	platformsRight->layout()->addWidget(addButton_);
	connect(addButton_, &QPushButton::clicked, this, [this] { stack_->setCurrentWidget(pickPage_); });
	group(T("Settings.Account"), list, nullptr, &accountBody_);
	group(T("Settings.Updates"), list, nullptr, &updatesBody_);
	auto *keys = new QHBoxLayout();
	keys->setSpacing(8);
	lockIcon_ = new QLabel(listPage_);
	lockIcon_->setPixmap(lineIcon(QStringLiteral("lock"), colors_.text3, 15, devicePixelRatioF()));
	keysNote_ = makeLabel(T("Settings.KeysNote").arg(storeName()), "keysNote", listPage_, true);
	keys->addWidget(lockIcon_, 0, Qt::AlignTop);
	keys->addWidget(keysNote_, 1);
	list->addLayout(keys);
	if (!Config::instance().storeAvailable())
		list->addWidget(makeLabel(T("Settings.NoStore"), "keysNote", listPage_, true));
	list->addStretch(1);
	stack_->addWidget(scroll);

	// Add platform: which one?
	pickPage_ = new QWidget(stack_);
	auto *pick = new QVBoxLayout(pickPage_);
	pick->setContentsMargins(24, 22, 24, 24);
	pick->setSpacing(16);
	auto *pickBack = makeButton(T("Settings.Platforms"), "quiet", 34, pickPage_, QStringLiteral("chevl"));
	pickBack->setIcon(lineIconSet(QStringLiteral("chevl"), colors_.text2));
	connect(pickBack, &QPushButton::clicked, this, &SettingsDialog::showList);
	auto *pbRow = new QHBoxLayout();
	pbRow->addWidget(pickBack);
	pbRow->addStretch(1);
	pick->addLayout(pbRow);
	pick->addWidget(makeLabel(T("Settings.Pick.Title"), "h1", pickPage_, true));
	auto *grid = new QGridLayout();
	grid->setSpacing(12);
	int i = 0;
	for (Platform p : {Platform::Twitch, Platform::YouTube, Platform::Kick, Platform::Custom}) {
		auto *b = new QPushButton(pickPage_);
		b->setObjectName(QStringLiteral("platformTile"));
		b->setFocusPolicy(Qt::StrongFocus);
		b->setCursor(Qt::PointingHandCursor);
		b->setMinimumHeight(76);
		b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		auto *row = new QHBoxLayout(b);
		row->setContentsMargins(16, 12, 16, 12);
		row->setSpacing(14);
		auto *logo = new QLabel(b);
		logo->setPixmap(platformTile(p, 40, devicePixelRatioF()));
		logo->setAttribute(Qt::WA_TransparentForMouseEvents);
		auto *name = makeLabel(platformName(p), "tileName", b);
		name->setAttribute(Qt::WA_TransparentForMouseEvents);
		row->addWidget(logo);
		row->addWidget(name, 1);
		b->setAccessibleName(T("Settings.Pick.Add").arg(platformName(p)));
		connect(b, &QPushButton::clicked, this, [this, p] { openNew(p); });
		grid->addWidget(b, i / 2, i % 2);
		++i;
	}
	pick->addLayout(grid);
	pick->addStretch(1);
	stack_->addWidget(pickPage_);

	// A platform's own page
	editPage_ = new QWidget(stack_);
	auto *edit = new QVBoxLayout(editPage_);
	edit->setContentsMargins(24, 22, 24, 24);
	edit->setSpacing(18);
	backToList_ = makeButton(T("Settings.Platforms"), "quiet", 34, editPage_);
	backToList_->setIcon(lineIconSet(QStringLiteral("chevl"), colors_.text2));
	connect(backToList_, &QPushButton::clicked, this, &SettingsDialog::showList);
	auto *backRow = new QHBoxLayout();
	backRow->addWidget(backToList_);
	backRow->addStretch(1);
	edit->addLayout(backRow);
	form_ = new PlatformForm(PlatformForm::Mode::Edit, editPage_);
	form_->applyTheme(colors_);
	edit->addWidget(form_);
	edit->addStretch(1);
	auto *editScroll = new QScrollArea(stack_);
	editScroll->setWidgetResizable(true);
	editScroll->setFrameShape(QFrame::NoFrame);
	editScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	editScroll->setWidget(editPage_);
	stack_->addWidget(editScroll);
	connect(form_, &PlatformForm::submitted, this, &SettingsDialog::saveEdit);
	connect(form_, &PlatformForm::canContinueChanged, this, [this](bool ok) { saveEdit_->setEnabled(ok); });

	footer_ = new QFrame(this);
	footer_->setObjectName(QStringLiteral("footer"));
	auto *foot = new QHBoxLayout(footer_);
	foot->setContentsMargins(20, 14, 20, 14);
	foot->setSpacing(8);
	removeOnEdit_ = makeButton(QString(), "quiet", 38, footer_);
	setTone(removeOnEdit_, "bad");
	cancelEdit_ = makeButton(T("Common.Cancel"), "secondary", 38, footer_);
	saveEdit_ = makeButton(T("Common.Save"), "primary", 38, footer_);
	close_ = makeButton(T("Common.Close"), "secondary", 38, footer_);
	foot->addWidget(removeOnEdit_);
	foot->addStretch(1);
	foot->addWidget(cancelEdit_);
	foot->addWidget(saveEdit_);
	foot->addWidget(close_);
	outer->addWidget(footer_);
	connect(close_, &QPushButton::clicked, this, &QDialog::accept);
	connect(cancelEdit_, &QPushButton::clicked, this, &SettingsDialog::showList);
	connect(saveEdit_, &QPushButton::clicked, this, &SettingsDialog::saveEdit);
	connect(removeOnEdit_, &QPushButton::clicked, this, [this] {
		// The confirm happens in the list, on the row itself.
		confirmingRemove_ = editId_;
		showList();
	});

	connect(&OutputManager::instance(), &OutputManager::liveChanged, this, [this] { refreshUpdates(); });
	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::signedInChanged, this, &SettingsDialog::refreshAccount);
	connect(&api, &BluFoxApi::summaryUpdated, this, &SettingsDialog::refreshAccount);
	connect(&api, &BluFoxApi::avatarUpdated, this, &SettingsDialog::refreshAccount);
	connect(&UpdateCheck::instance(), &UpdateCheck::checked, this, &SettingsDialog::refreshUpdates);
	connect(&UpdateCheck::instance(), &UpdateCheck::updateAvailable, this, &SettingsDialog::refreshUpdates);
	connect(&Updater::instance(), &Updater::changed, this, &SettingsDialog::refreshUpdates);

	resize(640, 620);
	showList();
}

void SettingsDialog::showList()
{
	stack_->setCurrentIndex(0);
	removeOnEdit_->hide();
	cancelEdit_->hide();
	saveEdit_->hide();
	close_->show();
	close_->setDefault(true);
	refreshPlatforms();
	refreshAccount();
	refreshUpdates();
}

void SettingsDialog::refreshPlatforms()
{
	clearLayout(platformsBody_);
	Config &cfg = Config::instance();
	OutputManager &om = OutputManager::instance();
	const MainStreamInfo main = om.mainStream();

	if (cfg.destinations.isEmpty()) {
		// Only OBS's own stream so far: the group teaches what to do.
		auto *empty = new QWidget(listPage_);
		auto *el = new QVBoxLayout(empty);
		el->setContentsMargins(18, 22, 18, 22);
		el->setSpacing(10);
		el->addWidget(makeLabel(T("Settings.Empty.Title"), "emptyTitle", empty, true));
		el->addWidget(makeLabel(T("Settings.Empty.Text"), "emptyText", empty, true));
		auto *add = makeButton(T("Settings.Add"), "primary", 40, empty);
		add->setIcon(lineIconSet(QStringLiteral("plus"), colors_.onEmber));
		connect(add, &QPushButton::clicked, this, [this] { stack_->setCurrentWidget(pickPage_); });
		auto *row = new QHBoxLayout();
		row->addWidget(add);
		row->addStretch(1);
		el->addLayout(row);
		platformsBody_->addWidget(empty);
		addButton_->hide(); // the page's only ember button is the one above
		return;
	}
	addButton_->show();

	// OBS's own stream: set in OBS, so the row opens OBS's Settings.
	auto *obsRow = new PlatformRow(64, listPage_);
	obsRow->setPlatform(main.platform,
			    main.platform == Platform::Custom ? T("Main.Name") : platformName(main.platform));
	obsRow->setSub(main.streamConfigured ? T("Settings.ObsRow") : T("Settings.ObsRow.NotSetUp"),
		       main.streamConfigured ? "" : "warn");
	auto *open = makeButton(T("Settings.Open"), "secondary", 34, obsRow);
	describe(open, T("Settings.Open"), T("Main.OpenSettings.Tip"));
	connect(open, &QPushButton::clicked, this, [] { openObsSettings(); });
	obsRow->right()->addWidget(open);
	platformsBody_->addWidget(obsRow);

	const int count = cfg.destinations.size();
	for (int i = 0; i < count; ++i) {
		const Destination d = cfg.destinations[i];
		const QString id = d.id;
		auto *row = new PlatformRow(64, listPage_);
		row->setPlatform(d.platform, d.displayName());
		row->setLast(i == count - 1);
		if (confirmingRemove_ == id) {
			// The row turns into the question; nothing else on the page changes.
			row->setConfirming(true);
			row->nameLabel()->setText(T("Settings.Remove.Ask").arg(d.displayName()));
			row->nameLabel()->setWordWrap(true);
			row->setSub(QString());
			auto *cancel = makeButton(T("Common.Cancel"), "quiet", 34, row);
			setTone(cancel, "text");
			auto *remove = makeButton(T("Settings.Remove"), "danger", 34, row);
			describe(remove, T("Settings.Remove.Name").arg(d.displayName()));
			connect(cancel, &QPushButton::clicked, this, [this] {
				confirmingRemove_.clear();
				QTimer::singleShot(0, this, &SettingsDialog::refreshPlatforms);
			});
			connect(remove, &QPushButton::clicked, this, [this, id] { removeConfirmed(id); });
			row->right()->addWidget(cancel);
			row->right()->addWidget(remove);
			row->setAccessibleName(row->nameLabel()->text());
			platformsBody_->addWidget(row);
			QTimer::singleShot(0, cancel, [cancel] { cancel->setFocus(); });
			continue;
		}
		const EncoderDecision dec = om.previewDecision(d, main);
		QString sub = QStringLiteral("%1p%2").arg(dec.effective.height).arg(dec.effective.fps);
		const char *tone = "";
		if (!cfg.hasKey(id)) {
			sub = T("Dock.NoKey");
			tone = "bad";
		}
		auto probe = probeText_.find(id);
		if (probe != probeText_.end()) {
			sub = probe->second;
			tone = probeOk_[id] ? "" : "bad";
		}
		row->setSub(sub, tone);
		auto *label = makeLabel(T("Settings.WithGoLive"), "switchLabel", row);
		auto *sw = new Switch(row);
		sw->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			      colors_.focus);
		sw->setChecked(d.startWithObs && d.enabled);
		sw->setAccessibleName(T("Settings.WithGoLive.Name").arg(d.displayName()));
		sw->setToolTip(T("Settings.WithGoLive.Tip"));
		label->setBuddy(sw);
		connect(sw, &Switch::clicked, this, [id](bool on) {
			if (Destination *dest = Config::instance().find(id)) {
				dest->startWithObs = on;
				if (on)
					dest->enabled = true;
				Config::instance().save();
				OutputManager::instance().reloadConfig();
			}
		});
		auto *more = new QToolButton(row);
		more->setObjectName(QStringLiteral("more"));
		more->setPopupMode(QToolButton::InstantPopup);
		more->setFocusPolicy(Qt::StrongFocus);
		more->setCursor(Qt::PointingHandCursor);
		more->setIcon(lineIconSet(QStringLiteral("dots"), colors_.text2));
		more->setIconSize(QSize(20, 20));
		more->setFixedSize(34, 34);
		more->setStyleSheet(
			QStringLiteral("QToolButton { border: 0; border-radius: 8px; background: transparent; }"
				       "QToolButton::menu-indicator { image: none; width: 0; }"
				       "QToolButton:hover { background: %1; }"
				       "QToolButton:focus { border: 2px solid %2; }")
				.arg(colors_.raised.name(), colors_.focus.name()));
		describe(more, T("Settings.More").arg(d.displayName()));
		auto *menu = new QMenu(more);
		menu->setStyleSheet(menuStyleSheet(colors_));
		menu->addAction(lineIconSet(QStringLiteral("edit"), colors_.text2), T("Settings.Edit"), this,
				[this, id] { openEdit(id); });
		menu->addAction(lineIconSet(QStringLiteral("refresh"), colors_.text2), T("Settings.Test"), this,
				[this, id] { testConnection(id); });
		menu->addSeparator();
		menu->addAction(lineIconSet(QStringLiteral("trash"), colors_.bad), T("Settings.Remove"), this,
				[this, id] {
					confirmingRemove_ = id;
					QTimer::singleShot(0, this, &SettingsDialog::refreshPlatforms);
				});
		more->setMenu(menu);
		row->right()->addWidget(label);
		row->right()->addWidget(sw);
		row->right()->addWidget(more);
		row->setAccessibleName(d.displayName() + QStringLiteral(". ") + sub);
		platformsBody_->addWidget(row);
	}
}

void SettingsDialog::refreshAccount()
{
	clearLayout(accountBody_);
	BluFoxApi &api = BluFoxApi::instance();
	auto *row = new QWidget(listPage_);
	row->setMinimumHeight(60);
	auto *l = new QHBoxLayout(row);
	l->setContentsMargins(14, 8, 14, 8);
	l->setSpacing(12);
	auto *pic = new QLabel(row);
	pic->setFixedSize(32, 32);
	auto *texts = new QVBoxLayout();
	texts->setSpacing(2);
	QPushButton *action = nullptr;
	if (api.isSignedIn()) {
		const QString name = api.summary().displayName;
		pic->setPixmap(avatarPixmap(api.avatar(), name, 32, devicePixelRatioF()));
		texts->addWidget(makeLabel(name.isEmpty() ? T("Settings.Connected") : name, "platformName", row));
		texts->addWidget(makeLabel(T("Settings.Account.Sub"), "platformSub", row));
		action = makeButton(T("Settings.Disconnect"), "quiet", 34, row);
		describe(action, T("Settings.Disconnect"), T("Settings.Disconnect.Tip"));
		connect(action, &QPushButton::clicked, this, [] { BluFoxApi::instance().signOut(); });
	} else {
		pic->setPixmap(foxMark(32, devicePixelRatioF()));
		texts->addWidget(makeLabel(T("Settings.NotConnected"), "platformName", row));
		texts->addWidget(makeLabel(T("Settings.NotConnected.Sub"), "platformSub", row, true));
		action = makeButton(T("Dock.Connect"), "secondary", 34, row);
		connect(action, &QPushButton::clicked, this, [this] { SetupWizard::showConnect(this); });
	}
	l->addWidget(pic);
	l->addLayout(texts, 1);
	l->addWidget(action);
	accountBody_->addWidget(row);
}

void SettingsDialog::refreshUpdates()
{
	clearLayout(updatesBody_);
	Config &cfg = Config::instance();
	UpdateCheck &uc = UpdateCheck::instance();
	Updater &up = Updater::instance();
	const QString current = UpdateCheck::currentVersion();

	auto switchRow = [this](const QString &title, const QString &sub, const QString &label, bool on, bool last,
				std::function<void(bool)> changed) {
		auto *row = new QFrame(listPage_);
		row->setObjectName(QStringLiteral("platformRow"));
		row->setProperty("last", last);
		row->setMinimumHeight(52);
		auto *l = new QHBoxLayout(row);
		l->setContentsMargins(14, 8, 14, 8);
		l->setSpacing(10);
		auto *texts = new QVBoxLayout();
		texts->setSpacing(2);
		texts->addWidget(makeLabel(title, "platformName", row, true));
		if (!sub.isEmpty())
			texts->addWidget(makeLabel(sub, "platformSub", row, true));
		l->addLayout(texts, 1);
		auto *lab = makeLabel(label, "switchLabel", row);
		auto *sw = new Switch(row);
		sw->setColors(colors_.ember, colors_.dark ? QColor(0x4a, 0x4f, 0x5e) : colors_.buttonBorder,
			      colors_.focus);
		sw->setChecked(on);
		sw->setAccessibleName(label);
		sw->setAccessibleDescription(sub);
		lab->setBuddy(sw);
		connect(sw, &Switch::clicked, this, [changed](bool v) { changed(v); });
		l->addWidget(lab);
		l->addWidget(sw);
		updatesBody_->addWidget(row);
	};

	if (cfg.updateCheckEnabled && uc.hasUpdate()) {
		const QString v = UpdateCheck::displayVersion(uc.latestTag());
		auto *row = new QFrame(listPage_);
		row->setObjectName(QStringLiteral("platformRow"));
		auto *outer = new QVBoxLayout(row);
		outer->setContentsMargins(14, 8, 14, 10);
		outer->setSpacing(8);
		auto *l = new QHBoxLayout();
		l->setSpacing(12);
		auto *fox = new QLabel(row);
		fox->setPixmap(foxMark(28, devicePixelRatioF()));
		auto *texts = new QVBoxLayout();
		texts->setSpacing(2);
		texts->addWidget(makeLabel(T("Settings.Update.Out").arg(v), "platformName", row));
		auto *sub = makeLabel(T("Settings.Update.YouHave").arg(current), "platformSub", row, true);
		texts->addWidget(sub);
		l->addWidget(fox);
		l->addLayout(texts, 1);
		outer->addLayout(l);
		const UpdateBlock block = up.block();
		const QString blockText = block == UpdateBlock::Recording ? T("Update.Blocked.Recording")
									  : T("Update.Blocked.Streaming");
		if (!Updater::supported()) {
			// macOS and Linux: the release page, nothing is downloaded.
			auto *b = makeButton(T("Update.ViewOnGitHub"), "secondary", 36, row);
			b->setIcon(lineIconSet(QStringLiteral("ext"), colors_.text));
			connect(b, &QPushButton::clicked, this, [url = uc.releaseUrl()] { openHttpsLink(url); });
			l->addWidget(b);
		} else {
			switch (up.state()) {
			case Updater::State::Idle:
			case Updater::State::Failed:
				if (block != UpdateBlock::None) {
					sub->setText(blockText);
				} else {
					auto *b = makeButton(T("Menu.Update").arg(v), "secondary", 36, row);
					b->setIcon(lineIconSet(QStringLiteral("download"), colors_.text));
					describe(b, b->text(), T("Settings.Update.Tip"));
					connect(b, &QPushButton::clicked, this,
						[tag = uc.latestTag()] { Updater::instance().start(tag); });
					l->addWidget(b);
					if (up.state() == Updater::State::Failed) {
						sub->setText(T(up.errorKey()));
						setTone(sub, "bad");
					}
				}
				break;
			case Updater::State::Fetching:
			case Updater::State::Downloading: {
				sub->setText(T("Update.Downloading").arg(UpdateCheck::displayVersion(up.tag())));
				auto *bar = new QProgressBar(row);
				bar->setObjectName(QStringLiteral("meter"));
				bar->setTextVisible(false);
				bar->setRange(0, 100);
				bar->setValue(up.progress());
				bar->setAccessibleName(sub->text());
				outer->addWidget(bar);
				auto *cancel = makeButton(T("Common.Cancel"), "quiet", 34, row);
				connect(cancel, &QPushButton::clicked, this, [] { Updater::instance().cancel(); });
				l->addWidget(cancel);
				break;
			}
			case Updater::State::Ready:
				if (block != UpdateBlock::None) {
					sub->setText(blockText);
					break;
				}
				{
					sub->setText(up.errorKey().isEmpty() ? T("Update.Ready.Text")
									     : T(up.errorKey()) + QLatin1Char(' ') +
										       T("Update.Ready.Text"));
					auto *restart = makeButton(T("Update.Restart"), "primary", 36, row);
					connect(restart, &QPushButton::clicked, this, [] {
						Updater::instance().installAndRestart(
							Config::instance().reopenObsAfterUpdate);
					});
					l->addWidget(restart);
					auto *reopen = new QCheckBox(T("Update.Reopen"), row);
					reopen->setObjectName(QStringLiteral("plainCheck"));
					reopen->setChecked(cfg.reopenObsAfterUpdate);
					connect(reopen, &QCheckBox::toggled, this, [](bool on) {
						Config::instance().reopenObsAfterUpdate = on;
						Config::instance().save();
					});
					outer->addWidget(reopen);
				}
				break;
			case Updater::State::Waiting:
				sub->setText(T("Update.Waiting.Text"));
				break;
			}
		}
		updatesBody_->addWidget(row);
	}

	const QString newest = uc.checking() ? T("Settings.Update.Checking")
					     : (uc.hasUpdate() ? T("Settings.Update.Running").arg(current)
							       : T("Settings.Update.Newest").arg(current));
	switchRow(newest, cfg.updateCheckEnabled ? QString() : T("Settings.Update.Off"), T("Settings.Update.Check"),
		  cfg.updateCheckEnabled, false, [this](bool on) {
			  Config::instance().updateCheckEnabled = on;
			  Config::instance().save();
			  if (on)
				  UpdateCheck::instance().checkIfDue(true);
			  QTimer::singleShot(0, this, &SettingsDialog::refreshUpdates);
		  });
	switchRow(T("Settings.Beta"), T("Settings.Beta.Sub"), T("Settings.Beta.Label"), uc.betaUpdates(), true,
		  [this](bool on) {
			  UpdateCheck::instance().setBetaUpdates(on);
			  QTimer::singleShot(0, this, &SettingsDialog::refreshUpdates);
		  });
}

void SettingsDialog::openEdit(const QString &id)
{
	const Destination *d = Config::instance().find(id);
	if (!d) {
		showList();
		return;
	}
	editId_ = id;
	editIsNew_ = false;
	form_->setDestination(*d, false);
	form_->applyTheme(colors_);
	stack_->setCurrentIndex(2);
	removeOnEdit_->setText(T("Settings.RemoveName").arg(d->displayName()));
	describe(removeOnEdit_, removeOnEdit_->text(), T("Settings.Remove.Tip"));
	removeOnEdit_->show();
	cancelEdit_->show();
	saveEdit_->show();
	saveEdit_->setEnabled(true);
	saveEdit_->setDefault(true);
	close_->hide();
	form_->focusFirstField();
}

void SettingsDialog::openNew(Platform p)
{
	const Destination d = newDestination(p);
	editId_ = d.id;
	editIsNew_ = true;
	form_->setDestination(d, true);
	form_->applyTheme(colors_);
	stack_->setCurrentIndex(2);
	removeOnEdit_->hide();
	cancelEdit_->show();
	saveEdit_->show();
	saveEdit_->setText(T("Common.Add"));
	saveEdit_->setEnabled(true);
	close_->hide();
	form_->focusFirstField();
}

void SettingsDialog::saveEdit()
{
	if (!form_->validate())
		return;
	Config &cfg = Config::instance();
	Destination d = form_->destination();
	std::string key = form_->takeKey();
	if (editIsNew_) {
		d.startWithObs = true;
		d.enabled = true;
		cfg.destinations.push_back(d);
	} else if (Destination *old = cfg.find(d.id)) {
		*old = d;
	}
	QPointer<QWidget> self(this);
	if (!key.empty())
		cfg.setKey(d.id, key, this, [self](bool stored) {
			if (!stored && self)
				QMessageBox::warning(self, T("Settings.Title"), T("Settings.SessionOnly"));
		});
	secrets::wipe(key);
	cfg.save();
	OutputManager::instance().reloadConfig();
	probeText_.erase(d.id);
	saveEdit_->setText(T("Common.Save"));
	showList();
}

void SettingsDialog::removeConfirmed(const QString &id)
{
	Config &cfg = Config::instance();
	OutputManager::instance().stop(id);
	// The key goes from the credential store first, then the row.
	cfg.removeKey(id);
	for (int i = 0; i < cfg.destinations.size(); ++i) {
		if (cfg.destinations[i].id == id) {
			cfg.destinations.removeAt(i);
			break;
		}
	}
	cfg.save();
	OutputManager::instance().reloadConfig();
	confirmingRemove_.clear();
	QTimer::singleShot(0, this, [this] {
		refreshPlatforms();
		addButton_->setFocus();
	});
}

void SettingsDialog::testConnection(const QString &id)
{
	const Destination *d = Config::instance().find(id);
	if (!d)
		return;
	const QString name = d->displayName();
	probeText_[id] = T("Settings.Test.Running");
	probeOk_[id] = true;
	refreshPlatforms();
	probeIngest(d->server, this, [this, id, name](ProbeResult r) {
		switch (r) {
		case ProbeResult::Reached:
			probeText_[id] = T("Settings.Test.Ok").arg(name);
			probeOk_[id] = true;
			break;
		case ProbeResult::Unreachable:
			probeText_[id] = T("Settings.Test.Unreachable").arg(name);
			probeOk_[id] = false;
			break;
		case ProbeResult::BadServer:
			probeText_[id] = T("Form.Error.ServerInvalid");
			probeOk_[id] = false;
			break;
		}
		if (stack_->currentIndex() == 0)
			refreshPlatforms();
	});
}

} // namespace blufox
