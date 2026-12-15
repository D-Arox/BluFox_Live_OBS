// SPDX-License-Identifier: GPL-2.0-or-later
#include "wizard.hpp"
#include "i18n.hpp"
#include "settings_dialog.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../multistream/speed_test.hpp"
#include "../net/blufox_api.hpp"
#include "../secrets/credential_store.hpp"

#include <QHBoxLayout>
#include <QMessageBox>
#include <QPointer>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>

namespace blufox {

namespace {

QLabel *heading(const QString &text, QWidget *parent)
{
	auto *l = new QLabel(text, parent);
	QFont f = l->font();
	f.setPointSizeF(f.pointSizeF() * 1.35);
	f.setBold(true);
	l->setFont(f);
	l->setWordWrap(true);
	return l;
}

void clearLayout(QLayout *layout)
{
	while (QLayoutItem *child = layout->takeAt(0)) {
		if (QWidget *w = child->widget())
			w->deleteLater();
		if (QLayout *l = child->layout())
			clearLayout(l);
		delete child;
	}
}

} // namespace

void SetupWizard::showWizard(QWidget *parent)
{
	static QPointer<SetupWizard> open;
	if (open) {
		open->raise();
		open->activateWindow();
		return;
	}
	auto *wizard = new SetupWizard(parent);
	wizard->setAttribute(Qt::WA_DeleteOnClose);
	open = wizard;
	wizard->show();
}

SetupWizard::SetupWizard(QWidget *parent) : QDialog(parent)
{
	setWindowTitle(T("Wizard.Title"));
	setWindowIcon(logoIcon());
	setMinimumSize(560, 520);
	colors_ = themeColors(palette());

	auto *layout = new QVBoxLayout(this);
	auto *top = new QHBoxLayout();
	auto *logo = new QLabel(this);
	logo->setPixmap(logoIcon().pixmap(28, 28));
	logo->setAccessibleName(QStringLiteral("BluFox Live"));
	stepLabel_ = new QLabel(this);
	makeMuted(stepLabel_, colors_);
	top->addWidget(logo);
	top->addWidget(stepLabel_, 1);
	layout->addLayout(top);

	pages_ = new QStackedWidget(this);
	pages_->addWidget(buildConnectStep());
	pages_->addWidget(buildPlatformsStep());
	pages_->addWidget(buildQualityStep());
	layout->addWidget(pages_, 1);

	auto *nav = new QHBoxLayout();
	back_ = new QPushButton(T("Wizard.Back"), this);
	skip_ = new QPushButton(T("Wizard.Skip"), this);
	next_ = new QPushButton(T("Wizard.Next"), this);
	describe(back_, T("Wizard.Back"));
	describe(skip_, T("Wizard.Skip"), T("Wizard.Skip.Tip"));
	describe(next_, T("Wizard.Next"));
	makePrimary(next_, colors_);
	nav->addWidget(back_);
	nav->addStretch(1);
	nav->addWidget(skip_);
	nav->addWidget(next_);
	layout->addLayout(nav);

	connect(back_, &QPushButton::clicked, this, [this] { goTo(step_ - 1); });
	connect(skip_, &QPushButton::clicked, this, [this] { goTo(step_ + 1); });
	connect(next_, &QPushButton::clicked, this, [this] {
		if (step_ < 2) {
			goTo(step_ + 1);
			return;
		}
		Config &cfg = Config::instance();
		if (!SettingsDialog::confirmTwitchRules(cfg.destinations, this))
			return;
		cfg.uploadKbps = static_cast<int>(uploadMbps_->value() * 1000.0);
		cfg.wizardDone = true;
		cfg.save();
		OutputManager::instance().reloadConfig();
		accept();
	});
	connect(this, &QDialog::rejected, this, [] {
		// Closing the wizard counts as "seen": it is in Tools if needed again.
		Config &cfg = Config::instance();
		cfg.wizardDone = true;
		cfg.save();
	});

	goTo(0);
}

QWidget *SetupWizard::buildConnectStep()
{
	auto *page = new QWidget(this);
	auto *l = new QVBoxLayout(page);
	l->addWidget(heading(T("Wizard.Connect.Title"), page));
	auto *intro = new QLabel(T("Wizard.Connect.Text"), page);
	intro->setWordWrap(true);
	l->addWidget(intro);
	auto *optional = new QLabel(T("Wizard.Connect.Optional"), page);
	optional->setWordWrap(true);
	makeMuted(optional, colors_);
	l->addWidget(optional);

	auto *scope = new QLabel(T("Wizard.Connect.Scope"), page);
	scope->setWordWrap(true);
	makeMuted(scope, colors_);
	l->addWidget(scope);

	connectState_ = new QLabel(page);
	connectState_->setWordWrap(true);
	l->addWidget(connectState_);

	connect_ = new QPushButton(T("Wizard.Connect.Button"), page);
	describe(connect_, T("Wizard.Connect.Button"), T("Wizard.Connect.Button.Tip"));
	makePrimary(connect_, colors_);
	connect_->setDefault(false);
	auto *row = new QHBoxLayout();
	row->addWidget(connect_);
	row->addStretch(1);
	l->addLayout(row);

	devicePanel_ = new DeviceCodePanel(page);
	devicePanel_->applyTheme(colors_);
	devicePanel_->hide();
	l->addWidget(devicePanel_);
	l->addStretch(1);

	connect(connect_, &QPushButton::clicked, this, [this] {
		connect_->hide();
		devicePanel_->show();
		devicePanel_->begin();
	});
	connect(devicePanel_, &DeviceCodePanel::finished, this, [this](bool ok) {
		devicePanel_->hide();
		refreshConnect();
		if (ok)
			goTo(1);
	});
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, [this] { goTo(step_); });
	return page;
}

QWidget *SetupWizard::buildPlatformsStep()
{
	auto *page = new QWidget(this);
	auto *l = new QVBoxLayout(page);
	l->addWidget(heading(T("Wizard.Platforms.Title"), page));
	auto *intro = new QLabel(T("Wizard.Platforms.Text"), page);
	intro->setWordWrap(true);
	l->addWidget(intro);

	platformStack_ = new QStackedWidget(page);
	picker_ = new PlatformPicker(platformStack_);
	form_ = new DestinationForm(platformStack_);
	platformStack_->addWidget(picker_);
	platformStack_->addWidget(form_);
	l->addWidget(platformStack_);

	auto *addedLabel = new QLabel(T("Wizard.Platforms.Added"), page);
	l->addWidget(addedLabel);
	// One row per platform with its own remove (×) button. OBS's own stream
	// has no ×: it is set in OBS's Settings -> Stream.
	auto *scroll = new QScrollArea(page);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::StyledPanel);
	scroll->setMaximumHeight(150);
	added_ = new QWidget(scroll);
	added_->setAccessibleName(T("Wizard.Platforms.Added"));
	addedRows_ = new QVBoxLayout(added_);
	addedRows_->setContentsMargins(6, 4, 6, 4);
	addedRows_->setSpacing(2);
	scroll->setWidget(added_);
	l->addWidget(scroll);

	connect(picker_, &PlatformPicker::picked, this, [this](Platform p) {
		Destination d;
		d.id = Config::newId();
		d.platform = p;
		d.server = QString::fromUtf8(platformInfo(p).defaultServer);
		const MainStreamInfo main = OutputManager::instance().mainStream();
		d.height = main.configured.height;
		d.bitrateKbps = defaultBitrateFor(p, d.height);
		d.audioKbps = main.audioKbps;
		d.audioTrack = main.audioTrack;
		form_->setDestination(d, true);
		platformStack_->setCurrentWidget(form_);
		form_->focusFirstField();
	});
	connect(form_, &DestinationForm::accepted, this, &SetupWizard::addFromForm);
	connect(form_, &DestinationForm::cancelled, this, [this] { platformStack_->setCurrentWidget(picker_); });
	return page;
}

void SetupWizard::addFromForm()
{
	Destination d = form_->destination();
	std::string key = form_->takeKey();
	Config &cfg = Config::instance();
	cfg.setKey(d.id, key, this, [this](bool stored) {
		if (!stored)
			QMessageBox::warning(this, T("Wizard.Title"), T("Settings.SessionOnly"));
	});
	secrets::wipe(key);
	cfg.destinations.push_back(d);
	cfg.save();
	platformStack_->setCurrentWidget(picker_);
	refreshPlatformList();
}

QWidget *SetupWizard::buildQualityStep()
{
	auto *page = new QWidget(this);
	auto *l = new QVBoxLayout(page);
	l->addWidget(heading(T("Wizard.Quality.Title"), page));
	auto *intro = new QLabel(T("Wizard.Quality.Text"), page);
	intro->setWordWrap(true);
	l->addWidget(intro);

	auto *uploadRow = new QHBoxLayout();
	auto *uploadLabel = new QLabel(T("Wizard.Quality.Upload"), page);
	uploadMbps_ = new QDoubleSpinBox(page);
	uploadMbps_->setRange(0.0, 10000.0);
	uploadMbps_->setDecimals(1);
	uploadMbps_->setSingleStep(1.0);
	uploadMbps_->setSuffix(QStringLiteral(" Mbit/s"));
	uploadMbps_->setSpecialValueText(T("Wizard.Quality.Unknown"));
	uploadMbps_->setValue(Config::instance().uploadKbps / 1000.0);
	uploadLabel->setBuddy(uploadMbps_);
	describe(uploadMbps_, T("Wizard.Quality.Upload"), T("Wizard.Quality.Upload.Tip"));
	uploadRow->addWidget(uploadLabel);
	uploadRow->addWidget(uploadMbps_);
	uploadRow->addStretch(1);
	l->addLayout(uploadRow);
	auto *howTo = new QLabel(T("Wizard.Quality.HowToMeasure"), page);
	howTo->setWordWrap(true);
	makeMuted(howTo, colors_);
	l->addWidget(howTo);

	// The upload test: a short test stream to the user's own Twitch ingest in
	// Twitch's bandwidth test mode. Only when the user clicks; no third-party
	// speed test service, nothing to BluFox.
	auto *testRow = new QHBoxLayout();
	speedTest_ = new QPushButton(T("SpeedTest.Button"), page);
	describe(speedTest_, T("SpeedTest.Button"), T("SpeedTest.Button.Tip"));
	speedTestCancel_ = new QPushButton(T("SpeedTest.Cancel"), page);
	describe(speedTestCancel_, T("SpeedTest.Cancel"));
	speedTestCancel_->hide();
	testRow->addWidget(speedTest_);
	testRow->addWidget(speedTestCancel_);
	testRow->addStretch(1);
	l->addLayout(testRow);
	speedTestInfo_ = new QLabel(page);
	speedTestInfo_->setWordWrap(true);
	speedTestInfo_->setTextFormat(Qt::PlainText);
	makeMuted(speedTestInfo_, colors_);
	l->addWidget(speedTestInfo_);
	speedTestResult_ = new QLabel(page);
	speedTestResult_->setWordWrap(true);
	speedTestResult_->setTextFormat(Qt::PlainText);
	speedTestResult_->hide();
	l->addWidget(speedTestResult_);

	SpeedTest &test = SpeedTest::instance();
	connect(speedTest_, &QPushButton::clicked, this, [this] {
		speedTestResult_->hide();
		SpeedTest::instance().start(speedTestTargetKbps(plannedTotalKbps_));
		refreshSpeedTest();
	});
	connect(speedTestCancel_, &QPushButton::clicked, this, [] { SpeedTest::instance().cancel(); });
	connect(&test, &SpeedTest::progress, this, [this](int secondsLeft) {
		speedTestResult_->setText(T("SpeedTest.Running").arg(secondsLeft));
		speedTestResult_->setAccessibleName(speedTestResult_->text());
		speedTestResult_->show();
	});
	connect(&test, &SpeedTest::finished, this, [this](SpeedResult r) {
		const QString mbps = QString::number(r.suggestedUploadKbps / 1000.0, 'f', 1);
		speedTestResult_->setText(r.verdict == SpeedVerdict::Limited ? T("SpeedTest.Result.Limited").arg(mbps)
									     : T("SpeedTest.Result.AtLeast").arg(mbps));
		speedTestResult_->setAccessibleName(speedTestResult_->text());
		speedTestResult_->show();
		// Filled in for the check below; the user can still change it.
		uploadMbps_->setValue(r.suggestedUploadKbps / 1000.0);
		refreshSpeedTest();
	});
	connect(&test, &SpeedTest::failed, this, [this](const QString &textKey) {
		speedTestResult_->setText(T(textKey));
		speedTestResult_->setAccessibleName(speedTestResult_->text());
		speedTestResult_->show();
		refreshSpeedTest();
	});
	// Closing the wizard ends a running test.
	connect(this, &QDialog::finished, this, [] { SpeedTest::instance().cancel(); });

	qualityRowsHost_ = new QWidget(page);
	qualityRows_ = new QVBoxLayout(qualityRowsHost_);
	qualityRows_->setContentsMargins(0, 6, 0, 0);
	l->addWidget(qualityRowsHost_);

	total_ = new QLabel(page);
	QFont tf = total_->font();
	tf.setBold(true);
	total_->setFont(tf);
	l->addWidget(total_);

	auto *verdictRow = new QHBoxLayout();
	verdictDot_ = new StatusDot(page);
	verdict_ = new QLabel(page);
	verdict_->setWordWrap(true);
	verdictAction_ = new QPushButton(page);
	verdictRow->addWidget(verdictDot_);
	verdictRow->addWidget(verdict_, 1);
	verdictRow->addWidget(verdictAction_);
	l->addLayout(verdictRow);

	suggestionsHost_ = new QWidget(page);
	suggestions_ = new QVBoxLayout(suggestionsHost_);
	suggestions_->setContentsMargins(0, 6, 0, 0);
	l->addWidget(suggestionsHost_);
	l->addStretch(1);

	connect(uploadMbps_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this] { refreshQuality(); });
	return page;
}

void SetupWizard::goTo(int step)
{
	step_ = qBound(0, step, 2);
	pages_->setCurrentIndex(step_);
	const char *names[] = {"Wizard.Step.Connect", "Wizard.Step.Platforms", "Wizard.Step.Quality"};
	stepLabel_->setText(T("Wizard.Step").arg(step_ + 1).arg(3).arg(T(names[step_])));
	setAccessibleDescription(stepLabel_->text());
	back_->setVisible(step_ > 0);
	skip_->setVisible(step_ == 0 && !BluFoxApi::instance().isSignedIn());
	next_->setText(step_ == 2 ? T("Wizard.Finish") : T("Wizard.Next"));
	// One ember button per screen: on step 1 that is "Connect BluFox".
	if (step_ == 0 && !BluFoxApi::instance().isSignedIn())
		makePlain(next_);
	else
		makePrimary(next_, colors_);
	describe(next_, next_->text());
	if (step_ == 0)
		refreshConnect();
	if (step_ == 1) {
		platformStack_->setCurrentWidget(picker_);
		refreshPlatformList();
	}
	if (step_ == 2)
		refreshQuality();
	pages_->currentWidget()->setFocus();
	if (step_ == 2)
		uploadMbps_->setFocus();
}

void SetupWizard::refreshConnect()
{
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	connectState_->setText(signedIn ? T("Wizard.Connect.Done") : QString());
	connectState_->setVisible(signedIn);
	connect_->setVisible(!signedIn && devicePanel_->isHidden());
	skip_->setVisible(step_ == 0 && !signedIn);
}

void SetupWizard::removeDestination(const QString &id)
{
	Config &cfg = Config::instance();
	const Destination *d = cfg.find(id);
	if (!d || !confirmRemove(d->displayName(), this))
		return;
	OutputManager::instance().stop(id);
	for (int i = 0; i < cfg.destinations.size(); ++i) {
		if (cfg.destinations[i].id == id) {
			cfg.destinations.removeAt(i);
			break;
		}
	}
	cfg.removeKey(id);
	cfg.save();
	OutputManager::instance().reloadConfig();
	// The × that was clicked is deleted with its row: rebuild on the next turn.
	QTimer::singleShot(0, this, [this] {
		refreshPlatformList();
		if (pages_->currentIndex() == 1)
			added_->setFocus();
	});
}

void SetupWizard::refreshPlatformList()
{
	clearLayout(addedRows_);
	auto addRow = [this](Platform p, const QString &name, const QString &note) {
		auto *row = new QWidget(added_);
		auto *h = new QHBoxLayout(row);
		h->setContentsMargins(0, 0, 0, 0);
		auto *icon = new QLabel(row);
		icon->setPixmap(platformIcon(p).pixmap(18, 18));
		auto *text = new QVBoxLayout();
		text->setSpacing(0);
		auto *label = new QLabel(name, row);
		label->setTextFormat(Qt::PlainText);
		text->addWidget(label);
		if (!note.isEmpty()) {
			auto *n = new QLabel(note, row);
			n->setWordWrap(true);
			n->setTextFormat(Qt::PlainText);
			makeMuted(n, colors_);
			text->addWidget(n);
		}
		h->addWidget(icon);
		h->addLayout(text, 1);
		row->setAccessibleName(note.isEmpty() ? name : QStringLiteral("%1. %2").arg(name, note));
		addedRows_->addWidget(row);
		return h;
	};

	// OBS's own stream, only when OBS could actually start it.
	const MainStreamInfo main = OutputManager::instance().mainStream();
	if (main.streamConfigured) {
		const QString name = main.platform == Platform::Custom
					     ? T("Main.Name")
					     : T("Wizard.Platforms.MainItem")
						       .arg(QString::fromUtf8(platformInfo(main.platform).displayName));
		QHBoxLayout *h = addRow(main.platform, name, T("Main.SetIn"));
		auto *open = new QPushButton(T("Main.OpenSettings"), added_);
		describe(open, T("Main.OpenSettings"), T("Main.OpenSettings.Tip"));
		connect(open, &QPushButton::clicked, this, [this] {
			openObsSettings();
			refreshPlatformList();
		});
		h->addWidget(open);
	}
	for (const Destination &d : Config::instance().destinations) {
		const MainStreamNeed need = mainStreamNeed(d.encoderMode, d.startWithObs, d.canvasUuid.isEmpty(),
							   main.streamConfigured, main.active);
		QHBoxLayout *h = addRow(d.platform, d.displayName(), mainNeedText(need));
		if (need == MainStreamNeed::SharesEncoder) {
			auto *own = new QPushButton(T("Need.UseOwn"), added_);
			describe(own, T("Need.UseOwn"), T("Need.UseOwn.Tip"));
			const QString id = d.id;
			connect(own, &QPushButton::clicked, this, [this, id] {
				if (Destination *dest = Config::instance().find(id)) {
					dest->encoderMode = EncoderMode::Own;
					Config::instance().save();
					OutputManager::instance().reloadConfig();
				}
				QTimer::singleShot(0, this, &SetupWizard::refreshPlatformList);
			});
			h->addWidget(own);
		}
		auto *remove = new QToolButton(added_);
		remove->setText(QStringLiteral("×"));
		remove->setAutoRaise(true);
		remove->setFocusPolicy(Qt::StrongFocus);
		describe(remove, T("Remove.Name").arg(d.displayName()), T("Remove.Tip"));
		remove->setAccessibleDescription(T("Remove.Tip"));
		const QString id = d.id;
		connect(remove, &QToolButton::clicked, this, [this, id] { removeDestination(id); });
		h->addWidget(remove);
	}
	if (addedRows_->count() == 0) {
		auto *none = new QLabel(T("Wizard.Platforms.None"), added_);
		makeMuted(none, colors_);
		addedRows_->addWidget(none);
	}
	addedRows_->addStretch(1);
}

void SetupWizard::refreshQuality()
{
	clearLayout(qualityRows_);
	clearLayout(suggestions_);

	OutputManager &om = OutputManager::instance();
	const MainStreamInfo main = om.mainStream();
	std::vector<OutputLoad> loads;
	std::vector<QString> ids;

	auto addRow = [this](Platform p, const QString &name, const QString &detail, int kbps) {
		auto *row = new QHBoxLayout();
		auto *icon = new QLabel(qualityRowsHost_);
		icon->setPixmap(platformIcon(p).pixmap(18, 18));
		auto *label = new QLabel(name, qualityRowsHost_);
		auto *det = new QLabel(detail, qualityRowsHost_);
		makeMuted(det, colors_);
		auto *rate = new QLabel(QStringLiteral("%1 Mbit/s").arg(QString::number(kbps / 1000.0, 'f', 1)),
					qualityRowsHost_);
		label->setAccessibleName(QStringLiteral("%1, %2, %3").arg(name, detail, rate->text()));
		row->addWidget(icon);
		row->addWidget(label);
		row->addWidget(det, 1);
		row->addWidget(rate);
		qualityRows_->addLayout(row);
	};

	const QString mainName = main.platform == Platform::Custom
					 ? T("Main.Name")
					 : QString::fromUtf8(platformInfo(main.platform).displayName);
	// OBS's own stream counts only when OBS could start it.
	if (main.streamConfigured) {
		OutputLoad l;
		l.name = mainName.toStdString();
		l.platform = main.platform;
		l.videoKbps = main.configured.bitrateKbps;
		l.audioKbps = main.audioKbps;
		l.height = main.configured.height;
		l.isMain = true;
		loads.push_back(l);
		ids.push_back(QString());
		addRow(main.platform, T("Dock.MainName").arg(mainName),
		       QStringLiteral("%1p%2").arg(main.configured.height).arg(main.configured.fps),
		       l.videoKbps + l.audioKbps);
	}
	for (const Destination &d : Config::instance().destinations) {
		if (!d.enabled)
			continue;
		const EncoderDecision dec = om.previewDecision(d, main);
		OutputLoad l;
		l.name = d.displayName().toStdString();
		l.platform = d.platform;
		l.videoKbps = dec.effective.bitrateKbps;
		l.audioKbps = d.audioKbps;
		l.height = dec.effective.height;
		loads.push_back(l);
		ids.push_back(d.id);
		const QString detail = QStringLiteral("%1p%2 · %3")
					       .arg(dec.effective.height)
					       .arg(dec.effective.fps)
					       .arg(dec.choice == EncoderChoice::ShareMain ? T("Dock.SharedEncoder")
											   : T("Dock.OwnEncoder"));
		addRow(d.platform, d.displayName(), detail, l.videoKbps + l.audioKbps);

		// Sharing suggestions
		if (dec.choice == EncoderChoice::ShareMain) {
			auto *s =
				new QLabel(T("Wizard.Quality.Shares").arg(d.displayName(), mainName), suggestionsHost_);
			s->setWordWrap(true);
			suggestions_->addWidget(s);
		} else if (main.streamConfigured &&
			   (dec.reason == EncoderReason::SettingsDiffer || dec.reason == EncoderReason::UserChoseOwn)) {
			Destination copy = d;
			copy.encoderMode = EncoderMode::Auto;
			copy.height = main.configured.height;
			copy.bitrateKbps = main.configured.bitrateKbps;
			MainEncoderInfo mi;
			mi.available = true;
			mi.video = main.configured;
			if (decideEncoder(d.platform, EncoderMode::Auto, om.wantedSettings(copy), mi).choice ==
			    EncoderChoice::ShareMain) {
				auto *row = new QHBoxLayout();
				auto *s = new QLabel(T("Wizard.Quality.CouldShare").arg(d.displayName(), mainName),
						     suggestionsHost_);
				s->setWordWrap(true);
				auto *b = new QPushButton(T("Wizard.Quality.UseSame"), suggestionsHost_);
				describe(b, T("Wizard.Quality.UseSame.Name").arg(d.displayName(), mainName));
				const QString id = d.id;
				const int h = main.configured.height;
				const int kbps = main.configured.bitrateKbps;
				connect(b, &QPushButton::clicked, this, [this, id, h, kbps] {
					if (Destination *dest = Config::instance().find(id)) {
						dest->encoderMode = EncoderMode::Auto;
						dest->height = h;
						dest->bitrateKbps = kbps;
						Config::instance().save();
					}
					QTimer::singleShot(0, this, &SetupWizard::refreshQuality);
				});
				row->addWidget(s, 1);
				row->addWidget(b);
				suggestions_->addLayout(row);
			}
		}
	}

	const int uploadKbps = static_cast<int>(uploadMbps_->value() * 1000.0);
	const UploadAssessment a = assessUpload(loads, uploadKbps);
	plannedTotalKbps_ = a.totalKbps;
	refreshSpeedTest();
	total_->setText(T("Wizard.Quality.Total").arg(QString::number(a.totalKbps / 1000.0, 'f', 1)));

	const QString load = extraEncoderLoadText(Config::instance().destinations);
	if (!load.isEmpty() && load != T("Load.AllShared")) {
		auto *l = new QLabel(load, suggestionsHost_);
		l->setWordWrap(true);
		suggestions_->addWidget(l);
	}

	verdictAction_->hide();
	switch (a.verdict) {
	case UploadVerdict::Unknown:
		verdictDot_->setColor(colors_.idle);
		verdict_->setText(T("Wizard.Quality.Verdict.Unknown"));
		break;
	case UploadVerdict::Ok:
		verdictDot_->setColor(colors_.ok);
		verdict_->setText(T("Wizard.Quality.Verdict.Ok"));
		break;
	case UploadVerdict::Tight:
		verdictDot_->setColor(colors_.warn);
		verdict_->setText(T("Wizard.Quality.Verdict.Tight"));
		break;
	case UploadVerdict::TooLow:
		verdictDot_->setColor(colors_.bad);
		verdict_->setText(T("Wizard.Quality.Verdict.TooLow")
					  .arg(QString::number(a.totalKbps / 1000.0, 'f', 1),
					       QString::number(uploadKbps / 1000.0, 'f', 1)));
		break;
	}
	if (a.verdict != UploadVerdict::Ok && a.verdict != UploadVerdict::Unknown && a.suggestLowerIndex >= 0) {
		const QString id = ids[static_cast<size_t>(a.suggestLowerIndex)];
		const QString name = QString::fromStdString(loads[static_cast<size_t>(a.suggestLowerIndex)].name);
		const int h = a.suggestHeight;
		const int kbps = a.suggestBitrateKbps;
		verdictAction_->setText(T("Banner.UploadLow.Action").arg(name).arg(h));
		describe(verdictAction_, verdictAction_->text());
		verdictAction_->disconnect();
		connect(verdictAction_, &QPushButton::clicked, this, [this, id, h, kbps] {
			if (Destination *dest = Config::instance().find(id)) {
				dest->height = h;
				dest->bitrateKbps = kbps;
				dest->encoderMode = EncoderMode::Own;
				Config::instance().save();
			}
			QTimer::singleShot(0, this, &SetupWizard::refreshQuality);
		});
		verdictAction_->show();
	}
	verdict_->setAccessibleName(verdict_->text());
}

void SetupWizard::refreshSpeedTest()
{
	const bool running = SpeedTest::instance().running();
	speedTestCancel_->setVisible(running);
	speedTest_->setVisible(!running);
	if (running) {
		speedTestInfo_->setText(T("SpeedTest.Explain"));
		return;
	}
	QString why;
	switch (SpeedTest::instance().check()) {
	case SpeedTestBlock::None:
		break;
	case SpeedTestBlock::NoTwitch:
		why = T("SpeedTest.Block.NoTwitch");
		break;
	case SpeedTestBlock::NotTwitchHost:
		why = T("SpeedTest.Block.NotTwitchHost");
		break;
	case SpeedTestBlock::Live:
		why = T("SpeedTest.Block.Live");
		break;
	}
	speedTest_->setEnabled(why.isEmpty());
	speedTestInfo_->setText(why.isEmpty() ? T("SpeedTest.Explain") : why);
	speedTestInfo_->setAccessibleName(speedTestInfo_->text());
}

} // namespace blufox
