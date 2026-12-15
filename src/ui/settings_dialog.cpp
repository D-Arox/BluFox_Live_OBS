// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings_dialog.hpp"
#include "i18n.hpp"
#include "widgets.hpp"
#include "wizard.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../secrets/credential_store.hpp"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <memory>

namespace blufox {

namespace {

QString encoderText(const EncoderDecision &d)
{
	if (d.choice == EncoderChoice::ShareMain)
		return T("Settings.Encoder.Shared");
	return T("Settings.Encoder.Own").arg(d.effective.bitrateKbps);
}

QTableWidgetItem *item(const QString &text, const QIcon &icon = QIcon())
{
	auto *it = new QTableWidgetItem(icon, text);
	it->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
	it->setToolTip(text);
	return it;
}

} // namespace

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
	setWindowTitle(T("Settings.Title"));
	setWindowIcon(logoIcon());
	setMinimumSize(720, 480);
	colors_ = themeColors(palette());
	destinations_ = Config::instance().destinations;

	auto *layout = new QVBoxLayout(this);

	table_ = new QTableWidget(0, 6, this);
	table_->setHorizontalHeaderLabels({T("Settings.Col.Platform"), T("Settings.Col.Server"),
					   T("Settings.Col.Encoder"), T("Settings.Col.Key"),
					   T("Settings.Col.StartsWithObs"), QString()});
	table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	table_->verticalHeader()->hide();
	table_->setSelectionBehavior(QAbstractItemView::SelectRows);
	table_->setSelectionMode(QAbstractItemView::SingleSelection);
	table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table_->setTabKeyNavigation(false);
	describe(table_, T("Settings.Table"), T("Settings.Table.Tip"));
	layout->addWidget(table_, 1);

	auto *rowButtons = new QHBoxLayout();
	auto *add = new QPushButton(T("Settings.Add"), this);
	edit_ = new QPushButton(T("Settings.Edit"), this);
	describe(add, T("Settings.Add"), T("Settings.Add.Tip"));
	describe(edit_, T("Settings.Edit"), T("Settings.Edit.Tip"));
	rowButtons->addWidget(add);
	rowButtons->addWidget(edit_);
	rowButtons->addStretch(1);
	layout->addLayout(rowButtons);

	load_ = new QLabel(this);
	load_->setWordWrap(true);
	layout->addWidget(load_);

#if defined(_WIN32)
	const QString store = T("Settings.Store.Windows");
#elif defined(__APPLE__)
	const QString store = T("Settings.Store.Mac");
#else
	const QString store = T("Settings.Store.Linux");
#endif
	auto *keysInfo = new QLabel(T("Settings.KeysInfo").arg(store), this);
	keysInfo->setWordWrap(true);
	makeMuted(keysInfo, colors_);
	layout->addWidget(keysInfo);
	if (!Config::instance().storeAvailable()) {
		auto *noStore = new QLabel(T("Settings.NoStore"), this);
		noStore->setWordWrap(true);
		layout->addWidget(noStore);
	}
	auto *twitch = new QLabel(T("Settings.TwitchRules"), this);
	twitch->setWordWrap(true);
	layout->addWidget(twitch);

	auto *accountBox = new QGroupBox(T("Settings.Account"), this);
	auto *accountLayout = new QHBoxLayout(accountBox);
	accountStatus_ = new QLabel(accountBox);
	accountStatus_->setWordWrap(true);
	account_ = new QPushButton(accountBox);
	accountLayout->addWidget(accountStatus_, 1);
	accountLayout->addWidget(account_);
	layout->addWidget(accountBox);

	updateCheck_ = new QCheckBox(T("Settings.UpdateCheck"), this);
	updateCheck_->setChecked(Config::instance().updateCheckEnabled);
	describe(updateCheck_, T("Settings.UpdateCheck"), T("Settings.UpdateCheck.Tip"));
	layout->addWidget(updateCheck_);

	auto *bottom = new QHBoxLayout();
	auto *wizard = new QPushButton(T("Settings.RunWizard"), this);
	describe(wizard, T("Settings.RunWizard"));
	auto *cancel = new QPushButton(T("Common.Cancel"), this);
	auto *save = new QPushButton(T("Common.Save"), this);
	describe(cancel, T("Common.Cancel"));
	describe(save, T("Common.Save"));
	makePrimary(save, colors_);
	bottom->addWidget(wizard);
	bottom->addStretch(1);
	bottom->addWidget(cancel);
	bottom->addWidget(save);
	layout->addLayout(bottom);

	connect(add, &QPushButton::clicked, this, &SettingsDialog::addDestination);
	connect(edit_, &QPushButton::clicked, this, &SettingsDialog::editSelected);
	connect(table_, &QTableWidget::itemActivated, this, [this] { editSelected(); });
	connect(table_, &QTableWidget::itemSelectionChanged, this,
		[this] { edit_->setEnabled(table_->currentRow() >= 1); });
	connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
	connect(save, &QPushButton::clicked, this, &SettingsDialog::save);
	connect(wizard, &QPushButton::clicked, this, [this] {
		reject();
		SetupWizard::showWizard(parentWidget());
	});
	connect(account_, &QPushButton::clicked, this, [this] {
		BluFoxApi &api = BluFoxApi::instance();
		if (api.isSignedIn()) {
			if (QMessageBox::question(this, T("Settings.Disconnect"), T("Settings.Disconnect.Confirm")) ==
			    QMessageBox::Yes)
				api.signOut();
		} else {
			QDialog dialog(this);
			dialog.setWindowTitle(T("SignIn.Title"));
			auto *l = new QVBoxLayout(&dialog);
			auto *panel = new DeviceCodePanel(&dialog);
			panel->applyTheme(colors_);
			l->addWidget(panel);
			connect(panel, &DeviceCodePanel::finished, &dialog,
				[&dialog](bool ok) { ok ? dialog.accept() : dialog.reject(); });
			panel->begin();
			dialog.exec();
			api.cancelDeviceLogin();
		}
		updateAccount();
	});
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, &SettingsDialog::updateAccount);
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, &SettingsDialog::updateAccount);

	fillTable();
	updateAccount();
	edit_->setEnabled(false);
	table_->setFocus();
}

SettingsDialog::~SettingsDialog()
{
	for (auto &entry : pendingKeys_)
		secrets::wipe(entry.second);
}

void SettingsDialog::fillTable()
{
	OutputManager &om = OutputManager::instance();
	const MainStreamInfo main = om.mainStream();
	table_->setRowCount(0);

	const QString mainName = main.platform == Platform::Custom
					 ? T("Main.Name")
					 : QString::fromUtf8(platformInfo(main.platform).displayName);
	table_->insertRow(0);
	table_->setItem(0, 0, item(mainName, platformIcon(main.platform)));
	table_->setItem(0, 1, item(main.streamConfigured ? T("Main.SetIn") : T("Main.NotSetUp")));
	table_->setItem(0, 2, item(T("Settings.MainEncoder")));
	table_->setItem(0, 3, item(T("Settings.MainKey")));
	table_->setItem(0, 4, item(T("Common.Yes")));
	for (int c = 0; c < 5; ++c)
		table_->item(0, c)->setToolTip(T("Settings.MainRow.Tip"));
	// OBS's own stream can't be removed here, only opened in OBS's Settings.
	auto *openObs = new QPushButton(T("Main.OpenSettings"), table_);
	describe(openObs, T("Main.OpenSettings"), T("Main.OpenSettings.Tip"));
	connect(openObs, &QPushButton::clicked, this, [this] {
		openObsSettings();
		QTimer::singleShot(0, this, &SettingsDialog::fillTable);
	});
	table_->setCellWidget(0, 5, openObs);

	for (const Destination &d : destinations_) {
		const int row = table_->rowCount();
		table_->insertRow(row);
		const bool hasKey = pendingKeys_.count(d.id) ? !pendingKeys_[d.id].empty()
							     : Config::instance().hasKey(d.id);
		table_->setItem(row, 0, item(d.displayName(), platformIcon(d.platform)));
		table_->setItem(row, 1, item(d.server));
		table_->setItem(row, 2,
				item(encoderText(om.previewDecision(d, main)) +
				     (d.delaySeconds > 0 ? T("Settings.Delay").arg(d.delaySeconds) : QString())));
		table_->setItem(row, 3, item(hasKey ? T("Settings.KeyStored") : T("Settings.KeyMissing")));
		table_->setItem(row, 4, item(d.startWithObs ? T("Common.Yes") : T("Common.No")));
		auto *remove = new QToolButton(table_);
		remove->setText(QStringLiteral("×"));
		remove->setAutoRaise(true);
		remove->setFocusPolicy(Qt::StrongFocus);
		describe(remove, T("Remove.Name").arg(d.displayName()), T("Remove.Tip"));
		remove->setAccessibleDescription(T("Remove.Tip"));
		const QString id = d.id;
		connect(remove, &QToolButton::clicked, this, [this, id] { removeDestination(id); });
		table_->setCellWidget(row, 5, remove);
	}
	table_->resizeColumnToContents(0);
	table_->resizeColumnToContents(5);
	load_->setText(extraEncoderLoadText(destinations_));
	load_->setVisible(!load_->text().isEmpty());
}

void SettingsDialog::addDestination()
{
	DestinationDialog dialog(nullptr, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	const Destination d = dialog.destination();
	destinations_.push_back(d);
	std::string key = dialog.takeKey();
	pendingKeys_[d.id] = key;
	secrets::wipe(key);
	fillTable();
	table_->selectRow(table_->rowCount() - 1);
}

void SettingsDialog::editSelected()
{
	const int row = table_->currentRow();
	if (row < 1 || row - 1 >= destinations_.size())
		return;
	Destination &d = destinations_[row - 1];
	DestinationDialog dialog(&d, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	d = dialog.destination();
	std::string key = dialog.takeKey();
	if (!key.empty()) {
		secrets::wipe(pendingKeys_[d.id]);
		pendingKeys_[d.id] = key;
	}
	secrets::wipe(key);
	fillTable();
	table_->selectRow(row);
}

void SettingsDialog::removeDestination(const QString &id)
{
	int index = -1;
	for (int i = 0; i < destinations_.size(); ++i)
		if (destinations_[i].id == id)
			index = i;
	if (index < 0)
		return;
	const Destination d = destinations_[index];
	if (!confirmRemove(d.displayName(), this))
		return;
	removed_ << d.id;
	auto it = pendingKeys_.find(d.id);
	if (it != pendingKeys_.end()) {
		secrets::wipe(it->second);
		pendingKeys_.erase(it);
	}
	destinations_.removeAt(index);
	// The clicked × belongs to the table: rebuild it on the next turn.
	QTimer::singleShot(0, this, [this] {
		fillTable();
		table_->setFocus();
	});
}

void SettingsDialog::updateAccount()
{
	BluFoxApi &api = BluFoxApi::instance();
	if (api.isSignedIn()) {
		const QString name = api.summary().displayName;
		accountStatus_->setText(name.isEmpty() ? T("Settings.Connected") : T("Settings.ConnectedAs").arg(name));
		account_->setText(T("Settings.Disconnect"));
		describe(account_, T("Settings.Disconnect"), T("Settings.Disconnect.Tip"));
	} else {
		accountStatus_->setText(T("Settings.NotConnected"));
		account_->setText(T("Settings.Connect"));
		describe(account_, T("Settings.Connect"), T("Settings.Connect.Tip"));
	}
}

bool SettingsDialog::confirmTwitchRules(const QVector<Destination> &destinations, QWidget *parent)
{
	OutputManager &om = OutputManager::instance();
	const MainStreamInfo main = om.mainStream();
	std::vector<NamedQuality> qualities;
	if (main.streamConfigured || main.active)
		qualities.push_back({"__main__", main.platform, main.encoder.video});
	for (const Destination &d : destinations)
		if (d.enabled)
			qualities.push_back(
				{d.displayName().toStdString(), d.platform, om.previewDecision(d, main).effective});
	const auto violations = twitchFirstViolations(qualities);
	if (violations.empty())
		return true;
	QStringList names;
	for (const auto &n : violations)
		names << QString::fromStdString(n == "__main__" ? T("Main.Name").toStdString() : n);
	return QMessageBox::warning(parent, T("Twitch.Warning.Title"),
				    T("Twitch.Warning.Text").arg(names.join(QStringLiteral(", "))),
				    QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Save;
}

void SettingsDialog::save()
{
	if (!confirmTwitchRules(destinations_, this))
		return;

	Config &cfg = Config::instance();
	QPointer<QWidget> parent = parentWidget();
	auto warned = std::make_shared<bool>(false);
	for (auto &entry : pendingKeys_) {
		if (!entry.second.empty()) {
			cfg.setKey(entry.first, entry.second, nullptr, [parent, warned](bool stored) {
				if (stored || *warned)
					return;
				*warned = true;
				QMessageBox::warning(parent, T("Settings.Title"), T("Settings.SessionOnly"));
			});
		}
		secrets::wipe(entry.second);
	}
	pendingKeys_.clear();
	for (const QString &id : removed_) {
		OutputManager::instance().stop(id);
		cfg.removeKey(id);
	}
	cfg.destinations = destinations_;
	cfg.updateCheckEnabled = updateCheck_->isChecked();
	cfg.save();
	OutputManager::instance().reloadConfig();
	accept();
}

} // namespace blufox
