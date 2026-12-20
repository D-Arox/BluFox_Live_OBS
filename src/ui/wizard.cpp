// SPDX-License-Identifier: GPL-2.0-or-later
#include "wizard.hpp"
#include "i18n.hpp"
#include "scene_builder.hpp"

#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../multistream/speed_test.hpp"
#include "../net/blufox_api.hpp"
#include "../secrets/credential_store.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QDateTime>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QShowEvent>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QUrl>

namespace blufox {

namespace {

constexpr int kWidth = 560;

QPointer<SetupWizard> g_open;

QPixmap tickPixmap(bool on, const ThemeColors &c, qreal dpr)
{
	QPixmap pm(QSize(24, 24) * dpr);
	pm.setDevicePixelRatio(dpr);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	if (on) {
		p.setPen(Qt::NoPen);
		p.setBrush(c.ember);
		p.drawEllipse(QRectF(0, 0, 24, 24));
		p.drawPixmap(QRectF(4.5, 4.5, 15, 15), lineIcon(QStringLiteral("check"), c.onEmber, 15, dpr), QRectF());
	} else {
		p.setPen(QPen(c.buttonBorder, 2));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(QRectF(1, 1, 22, 22));
	}
	return pm;
}

struct PlanLoad {
	QString id; // empty: OBS's own stream
	QString name;
	Platform platform = Platform::Custom;
	VideoSettings video;
	int audioKbps = 160;
	int totalKbps() const { return qMax(0, video.bitrateKbps) + qMax(0, audioKbps); }
};

// What Go live would send right now: OBS's stream (when it joins) and every
// switched-on platform with a key, each at what it really sends (see
// goLiveStreams).
std::vector<PlanLoad> plannedLoads()
{
	OutputManager &om = OutputManager::instance();
	const MainStreamInfo info = om.mainStream();
	const Config &cfg = Config::instance();
	GoLiveMain main;
	main.configured = info.streamConfigured;
	main.withGoLive = cfg.mainWithGoLive;
	main.platform = info.platform;
	main.video = info.configured;
	main.audioKbps = info.audioKbps;
	main.audioTrack = info.audioTrack;
	std::vector<GoLiveDestination> destinations;
	for (const Destination &d : cfg.destinations) {
		GoLiveDestination g;
		g.id = d.id.toStdString();
		g.name = d.displayName().toStdString();
		g.platform = d.platform;
		g.enabled = d.enabled;
		g.startWithObs = d.startWithObs;
		g.hasKey = cfg.hasKey(d.id);
		g.mode = d.encoderMode;
		g.wanted = om.wantedSettings(d);
		g.onMainCanvas = d.canvasUuid.isEmpty();
		g.audioKbps = d.audioKbps;
		g.audioTrack = d.audioTrack;
		destinations.push_back(g);
	}
	std::vector<PlanLoad> out;
	for (const GoLiveStream &s : goLiveStreams(main, destinations)) {
		PlanLoad l;
		l.id = QString::fromStdString(s.id);
		l.name = !s.isMain ? QString::fromStdString(s.name)
				   : (s.platform == Platform::Custom ? T("Main.Name") : platformName(s.platform));
		l.platform = s.platform;
		l.video = s.video;
		l.audioKbps = s.audioKbps;
		out.push_back(l);
	}
	return out;
}

int plannedTotalKbps(const std::vector<PlanLoad> &plan)
{
	long long total = 0;
	for (const PlanLoad &l : plan)
		total += l.totalKbps();
	return static_cast<int>(qMin<long long>(total, 1000000000LL));
}

// "5.8" or "12": one decimal below 10 Mbit/s, none from there, never "7.0".
QString mbit(int kbps)
{
	const double m = qMax(0, kbps) / 1000.0;
	QString t = QString::number(m, 'f', m < 10.0 ? 1 : 0);
	if (t.endsWith(QLatin1String(".0")))
		t.chop(2);
	return t;
}

// The same, rounded down: for what the line carried, so it never says more
// than the test showed.
QString mbitDown(int kbps)
{
	const int k = qMax(0, kbps);
	return mbit(k < 10000 ? k / 100 * 100 : k / 1000 * 1000);
}

QString quality(const VideoSettings &v)
{
	return QStringLiteral("%1p%2").arg(v.height).arg(v.fps);
}

QWidget *chip(const PlanLoad &l, const QString &q, QWidget *parent)
{
	auto *f = new QFrame(parent);
	f->setObjectName(QStringLiteral("chip"));
	auto *row = new QHBoxLayout(f);
	row->setContentsMargins(6, 6, 12, 6);
	row->setSpacing(8);
	auto *logo = new QLabel(f);
	logo->setPixmap(platformTile(l.platform, 24, f->devicePixelRatioF()));
	row->addWidget(logo);
	row->addWidget(makeLabel(l.name, "chipName", f));
	row->addWidget(makeLabel(q, "chipQuality", f));
	f->setAccessibleName(l.name + QStringLiteral(", ") + q);
	return f;
}

} // namespace

void SetupWizard::showWizard(QWidget *parent, int step)
{
	if (g_open) {
		g_open->setStep(step);
		g_open->raise();
		g_open->activateWindow();
		return;
	}
	auto *wizard = new SetupWizard(parent, step, false);
	wizard->setAttribute(Qt::WA_DeleteOnClose);
	g_open = wizard;
	wizard->show();
}

void SetupWizard::showConnect(QWidget *parent)
{
	if (g_open) {
		g_open->setStep(Connect);
		g_open->raise();
		g_open->activateWindow();
		return;
	}
	auto *wizard = new SetupWizard(parent, Connect, true);
	wizard->setAttribute(Qt::WA_DeleteOnClose);
	g_open = wizard;
	wizard->show();
}

QWidget *SetupWizard::page(QVBoxLayout **layout)
{
	auto *w = new QWidget(pages_);
	auto *l = new QVBoxLayout(w);
	l->setContentsMargins(28, 24, 28, 28);
	l->setSpacing(16);
	*layout = l;
	pages_->addWidget(w);
	return w;
}

SetupWizard::SetupWizard(QWidget *parent, int step, bool connectOnly) : QDialog(parent), connectOnly_(connectOnly)
{
	setObjectName(QStringLiteral("blufoxWizard"));
	setWindowTitle(connectOnly ? T("SignIn.Title") : T("Wizard.Title"));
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
	// 1a. Start
	pageWidgets_[ConnectStart] = page(&l);
	startFox_ = new QLabel(pageWidgets_[ConnectStart]);
	startFox_->setFixedSize(64, 64);
	l->addWidget(startFox_);
	l->addWidget(makeLabel(T("Wizard.Connect.Title"), "h1", pageWidgets_[ConnectStart], true));
	l->addWidget(makeLabel(T("Wizard.Connect.Text"), "p", pageWidgets_[ConnectStart], true));
	l->addWidget(makeLabel(T("Wizard.Connect.Optional"), "note", pageWidgets_[ConnectStart], true));

	// 1b. Code
	pageWidgets_[ConnectCode] = page(&l);
	l->addWidget(makeLabel(T("Wizard.Code.Title"), "h1", pageWidgets_[ConnectCode], true));
	l->addWidget(makeLabel(T("Wizard.Code.Text"), "p", pageWidgets_[ConnectCode], true));
	code_ = new QLabel(pageWidgets_[ConnectCode]);
	code_->setObjectName(QStringLiteral("code"));
	code_->setAlignment(Qt::AlignCenter);
	code_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
	code_->setFocusPolicy(Qt::StrongFocus);
	QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	mono.setPixelSize(38);
	mono.setBold(true);
	mono.setLetterSpacing(QFont::PercentageSpacing, 118);
	code_->setFont(mono);
	l->addWidget(code_);
	auto *codeButtons = new QHBoxLayout();
	codeButtons->setSpacing(10);
	openBrowser_ =
		makeButton(T("Wizard.Code.Open"), "primary", 44, pageWidgets_[ConnectCode], QStringLiteral("ext"));
	copyCode_ =
		makeButton(T("Wizard.Code.Copy"), "secondary", 44, pageWidgets_[ConnectCode], QStringLiteral("copy"));
	describe(openBrowser_, T("Wizard.Code.Open"), T("Wizard.Code.Open.Tip"));
	codeButtons->addWidget(openBrowser_);
	codeButtons->addWidget(copyCode_);
	codeButtons->addStretch(1);
	l->addLayout(codeButtons);
	auto *waitRow = new QHBoxLayout();
	waitRow->setSpacing(8);
	waitSpinner_ = new Spinner(16, pageWidgets_[ConnectCode]);
	waitRow->addWidget(waitSpinner_);
	waitRow->addWidget(makeLabel(T("Wizard.Code.Waiting"), "body", pageWidgets_[ConnectCode]), 1);
	l->addLayout(waitRow);
	connect(openBrowser_, &QPushButton::clicked, this, [this] { openHttpsLink(openUri_); });
	connect(copyCode_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(userCode_); });

	// 1c. Connected
	pageWidgets_[Connected] = page(&l);
	auto *connectedRow = new QHBoxLayout();
	connectedRow->setSpacing(14);
	connectedMark_ = new BigMark(pageWidgets_[Connected]);
	connectedRow->addWidget(connectedMark_);
	auto *connectedText = new QVBoxLayout();
	connectedText->setSpacing(4);
	connectedText->addWidget(makeLabel(T("Wizard.Connected.Title"), "h1", pageWidgets_[Connected], true));
	auto *who = new QHBoxLayout();
	who->setSpacing(8);
	connectedAvatar_ = new QLabel(pageWidgets_[Connected]);
	connectedAvatar_->setFixedSize(22, 22);
	connectedName_ = makeLabel(QString(), "p", pageWidgets_[Connected]);
	who->addWidget(connectedAvatar_);
	who->addWidget(connectedName_, 1);
	connectedText->addLayout(who);
	connectedRow->addLayout(connectedText, 1);
	l->addLayout(connectedRow);
	l->addWidget(makeLabel(T("Wizard.Connected.Wrong"), "note", pageWidgets_[Connected], true));

	// 1d. Code ran out (or was declined, or BluFox can't be reached)
	pageWidgets_[CodeFailed] = page(&l);
	auto *failRow = new QHBoxLayout();
	failRow->setSpacing(14);
	failedMark_ = new BigMark(pageWidgets_[CodeFailed]);
	failedTitle_ = makeLabel(QString(), "h1", pageWidgets_[CodeFailed], true);
	failRow->addWidget(failedMark_);
	failRow->addWidget(failedTitle_, 1);
	l->addLayout(failRow);
	failedText_ = makeLabel(QString(), "p", pageWidgets_[CodeFailed], true);
	l->addWidget(failedText_);

	// 2a. Pick platforms
	pageWidgets_[Pick] = page(&l);
	l->addWidget(makeLabel(T("Wizard.Pick.Title"), "h1", pageWidgets_[Pick], true));
	l->addWidget(makeLabel(T("Wizard.Pick.Text"), "p", pageWidgets_[Pick], true));
	auto *grid = new QGridLayout();
	grid->setSpacing(12);
	int i = 0;
	for (Platform p : {Platform::Twitch, Platform::YouTube, Platform::Kick, Platform::Custom}) {
		Tile t;
		t.platform = p;
		t.button = new QPushButton(pageWidgets_[Pick]);
		t.button->setObjectName(QStringLiteral("platformTile"));
		t.button->setCheckable(true);
		t.button->setFocusPolicy(Qt::StrongFocus);
		t.button->setCursor(Qt::PointingHandCursor);
		t.button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		t.button->setMinimumHeight(76);
		auto *row = new QHBoxLayout(t.button);
		row->setContentsMargins(16, 12, 16, 12);
		row->setSpacing(14);
		t.logo = new QLabel(t.button);
		t.logo->setFixedSize(40, 40);
		t.logo->setAttribute(Qt::WA_TransparentForMouseEvents);
		auto *names = new QVBoxLayout();
		names->setSpacing(3);
		auto *name = makeLabel(platformName(p), "tileName", t.button);
		name->setAttribute(Qt::WA_TransparentForMouseEvents);
		t.sub = makeLabel(QString(), "tileSub", t.button);
		t.sub->setAttribute(Qt::WA_TransparentForMouseEvents);
		names->addWidget(name);
		names->addWidget(t.sub);
		t.tick = new QLabel(t.button);
		t.tick->setFixedSize(24, 24);
		t.tick->setAttribute(Qt::WA_TransparentForMouseEvents);
		row->addWidget(t.logo);
		row->addLayout(names, 1);
		row->addWidget(t.tick);
		connect(t.button, &QPushButton::toggled, this, [this] { refreshTiles(); });
		grid->addWidget(t.button, i / 2, i % 2);
		tiles_.push_back(t);
		++i;
	}
	l->addLayout(grid);

	// 2b-2f. One platform's key
	pageWidgets_[Key] = page(&l);
	form_ = new PlatformForm(PlatformForm::Mode::Setup, pageWidgets_[Key]);
	l->addWidget(form_);
	connect(form_, &PlatformForm::canContinueChanged, this, [this](bool ok) {
		if (page_ == Key)
			nextBtn_->setEnabled(ok);
	});
	connect(form_, &PlatformForm::submitted, this, [this] { nextBtn_->click(); });

	// 3a. Checking
	pageWidgets_[Checking] = page(&l);
	l->addWidget(makeLabel(T("Wizard.Check.Title"), "h1", pageWidgets_[Checking], true));
	checkText_ = makeLabel(QString(), "p", pageWidgets_[Checking], true);
	l->addWidget(checkText_);
	checkBar_ = new QProgressBar(pageWidgets_[Checking]);
	checkBar_->setObjectName(QStringLiteral("meter"));
	checkBar_->setProperty("tone", QStringLiteral("ember"));
	checkBar_->setTextVisible(false);
	checkBar_->setRange(0, 1000);
	checkBar_->setAccessibleName(T("Wizard.Check.Title"));
	l->addWidget(checkBar_);
	checkStep_ = makeLabel(QString(), "note", pageWidgets_[Checking], true);
	l->addWidget(checkStep_);
	checkTicker_.setInterval(33);
	connect(&checkTicker_, &QTimer::timeout, this, [this] {
		const qint64 ms = QDateTime::currentMSecsSinceEpoch() - checkStartMs_;
		// Against the longest the test can take: it ends sooner when the
		// line reaches its limit.
		checkBar_->setValue(int(qMin<qint64>(980, ms * 1000 / qMax<qint64>(1, checkDurationMs_ + 1500))));
	});

	// 3b-3e. Result
	pageWidgets_[Result] = page(&l);
	resultLayout_ = l;

	// Footer: Back or Skip on the left, one ember button on the right.
	footer_ = new QFrame(this);
	footer_->setObjectName(QStringLiteral("footer"));
	footerRow_ = new QHBoxLayout(footer_);
	footerRow_->setContentsMargins(20, 14, 20, 14);
	footerRow_->setSpacing(8);
	backBtn_ = makeButton(T("Wizard.Back"), "quiet", 40, footer_);
	skipBtn_ = makeButton(T("Wizard.Skip"), "quiet", 40, footer_);
	skipRightBtn_ = makeButton(T("Wizard.Skip"), "quiet", 40, footer_);
	nextBtn_ = makeButton(T("Wizard.Next"), "primary", 40, footer_);
	describe(skipBtn_, T("Wizard.Skip"), T("Wizard.Skip.Tip"));
	describe(skipRightBtn_, T("Wizard.Skip"), T("Wizard.Skip.Tip"));
	footerRow_->addWidget(backBtn_);
	footerRow_->addWidget(skipBtn_);
	footerRow_->addStretch(1);
	footerRow_->addWidget(skipRightBtn_);
	footerRow_->addWidget(nextBtn_);
	outer->addWidget(footer_);
	// Enter does the main thing; on a focused Back or Skip, Enter presses that.
	for (QPushButton *b : {backBtn_, skipBtn_, skipRightBtn_, nextBtn_})
		b->setAutoDefault(true);
	nextBtn_->setDefault(true);

	connect(backBtn_, &QPushButton::clicked, this, [this] {
		switch (page_) {
		case ConnectCode:
			BluFoxApi::instance().cancelDeviceLogin();
			showPage(ConnectStart);
			break;
		case Pick:
			setStep(Connect);
			break;
		case Key:
			if (queueIndex_ > 0) {
				--queueIndex_;
				showKeyPage();
			} else {
				showPage(Pick);
			}
			break;
		case Checking:
		case Result:
			SpeedTest::instance().cancel();
			setStep(Platforms);
			break;
		default:
			break;
		}
	});
	auto skip = [this] {
		if (page_ == ConnectCode || page_ == ConnectStart || page_ == CodeFailed) {
			BluFoxApi::instance().cancelDeviceLogin();
			if (connectOnly_)
				reject();
			else
				setStep(Platforms);
		} else if (page_ == Checking) {
			SpeedTest::instance().cancel();
			showResult(false, SpeedResult(), QString(), SpeedTestBlock::None);
		}
	};
	connect(skipBtn_, &QPushButton::clicked, this, skip);
	connect(skipRightBtn_, &QPushButton::clicked, this, skip);
	connect(nextBtn_, &QPushButton::clicked, this, [this] {
		switch (page_) {
		case ConnectStart:
		case CodeFailed:
			startConnect();
			break;
		case Connected:
			if (connectOnly_)
				accept();
			else
				setStep(Platforms);
			break;
		case Pick:
			pickNext();
			break;
		case Key:
			saveKeyPage();
			break;
		case Result:
			finish();
			break;
		default:
			break;
		}
	});

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::deviceCodeReady, this,
		[this](const QString &userCode, const QString &, const QString &openUri, int) {
			userCode_ = userCode;
			openUri_ = openUri;
			code_->setText(userCode);
			code_->setAccessibleName(T("Wizard.Code.Name").arg(userCode));
			openBrowser_->setEnabled(true);
			copyCode_->setEnabled(true);
		});
	connect(&api, &BluFoxApi::deviceLoginFinished, this, [this](bool ok, const QString &errorKey) {
		if (page_ != ConnectCode)
			return;
		if (ok) {
			refreshConnected();
			showPage(Connected);
			return;
		}
		const bool expired = errorKey == QLatin1String("SignIn.Error.Expired");
		failedMark_->set("info", colors_);
		failedTitle_->setText(expired ? T("Wizard.Expired.Title") : T("Wizard.Failed.Title"));
		failedText_->setText(expired ? T("Wizard.Expired.Text") : T(errorKey));
		showPage(CodeFailed);
	});
	connect(&api, &BluFoxApi::summaryUpdated, this, &SetupWizard::refreshConnected);
	connect(&api, &BluFoxApi::avatarUpdated, this, &SetupWizard::refreshConnected);

	SpeedTest &test = SpeedTest::instance();
	connect(&test, &SpeedTest::progress, this, [this](int permille, int kbps) {
		if (page_ != Checking)
			return;
		checkStep_->setText(T("Wizard.Check.Step").arg(mbit(kbps)));
		if (!checkTicker_.isActive())
			checkBar_->setValue(qMin(980, permille));
	});
	connect(&test, &SpeedTest::finished, this, [this](SpeedResult r) {
		if (page_ == Checking)
			showResult(true, r, QString(), SpeedTestBlock::None);
	});
	connect(&test, &SpeedTest::failed, this, [this](const QString &key) {
		if (page_ == Checking && key != QLatin1String("SpeedTest.Cancelled"))
			showResult(false, SpeedResult(), key, SpeedTestBlock::None);
	});
	// Closing setup ends a running test, and counts as "seen": it is in the
	// dock's "…" menu and in Tools if needed again.
	connect(this, &QDialog::finished, this, [] {
		SpeedTest::instance().cancel();
		BluFoxApi::instance().cancelDeviceLogin();
		Config &cfg = Config::instance();
		if (!cfg.wizardDone) {
			cfg.wizardDone = true;
			cfg.save();
		}
	});

	applyTheme();
	setStep(step);
}

void SetupWizard::keyPressEvent(QKeyEvent *e)
{
	// Enter does the main thing: the ember button (QDialog would otherwise
	// press the focused button, which may be Back).
	if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && nextBtn_->isVisible() &&
	    nextBtn_->isEnabled() && !qobject_cast<QPushButton *>(focusWidget())) {
		nextBtn_->click();
		return;
	}
	QDialog::keyPressEvent(e);
}

void SetupWizard::applyTheme()
{
	setStyleSheet(dialogStyleSheet(colors_, objectName()));
	const qreal dpr = devicePixelRatioF();
	startFox_->setPixmap(foxMark(64, dpr));
	openBrowser_->setIcon(lineIconSet(QStringLiteral("ext"), colors_.onEmber));
	copyCode_->setIcon(lineIconSet(QStringLiteral("copy"), colors_.text));
	waitSpinner_->setColor(colors_.warn);
	connectedMark_->set("ok", colors_);
	form_->applyTheme(colors_);
	for (Tile &t : tiles_)
		t.logo->setPixmap(platformTile(t.platform, 40, dpr));
	refreshTiles();
}

void SetupWizard::buildStepBar()
{
	stepBar_ = new QFrame(this);
	auto *row = new QHBoxLayout(stepBar_);
	row->setContentsMargins(28, 18, 28, 0);
	row->setSpacing(10);
	stepBar_->setAccessibleName(T("Wizard.Steps"));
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

void SetupWizard::setStep(int step)
{
	step_ = qBound(0, step, 2);
	const char *names[] = {"Wizard.Step.Connect", "Wizard.Step.Platforms", "Wizard.Step.Ready"};
	for (int i = 0; i < 3; ++i) {
		const char *state = i < step_ ? "done" : (i == step_ ? "now" : "todo");
		stepBars_[i]->setProperty("state", QString::fromLatin1(state));
		stepLabels_[i]->setProperty("state", QString::fromLatin1(state));
		repolish(stepBars_[i]);
		repolish(stepLabels_[i]);
		QString text = QStringLiteral("%1. %2").arg(i + 1).arg(T(names[i]));
		if (i == 0 && i == step_)
			text = T("Wizard.Step.Optional").arg(text);
		QString html = text.toHtmlEscaped();
		if (i < step_) {
			// A green tick before a finished step.
			html = QStringLiteral("<span style=\"color:%1;\">&#10003;</span>&nbsp;%2")
				       .arg(colors_.ok.name(), html);
		}
		stepLabels_[i]->setText(html);
		stepLabels_[i]->setAccessibleName(
			text + QStringLiteral(", ") +
			(i < step_ ? T("Wizard.Step.Done")
				   : (i == step_ ? T("Wizard.Step.Now") : T("Wizard.Step.Todo"))));
	}
	stepBar_->setVisible(!connectOnly_);
	switch (step_) {
	case Connect:
		if (BluFoxApi::instance().isSignedIn()) {
			refreshConnected();
			showPage(Connected);
		} else {
			showPage(ConnectStart);
		}
		break;
	case Platforms:
		refreshTiles();
		showPage(Pick);
		break;
	case Ready:
		startCheck();
		break;
	}
}

void SetupWizard::showPage(Page p)
{
	page_ = p;
	pages_->setCurrentWidget(pageWidgets_[p]);
	backBtn_->hide();
	skipBtn_->hide();
	skipRightBtn_->hide();
	nextBtn_->show();
	nextBtn_->setEnabled(true);
	switch (p) {
	case ConnectStart:
		skipBtn_->setVisible(true);
		nextBtn_->setText(T("Wizard.Connect.Button"));
		break;
	case ConnectCode:
		backBtn_->show();
		skipRightBtn_->show();
		// Open browser is this screen's one ember button.
		nextBtn_->hide();
		break;
	case Connected:
		nextBtn_->setText(connectOnly_ ? T("Wizard.Done") : T("Wizard.Next"));
		break;
	case CodeFailed:
		skipBtn_->show();
		nextBtn_->setText(T("Wizard.NewCode"));
		break;
	case Pick:
		backBtn_->setVisible(!connectOnly_);
		nextBtn_->setText(T("Wizard.Next"));
		break;
	case Key:
		backBtn_->show();
		nextBtn_->setText(T("Wizard.Next"));
		nextBtn_->setEnabled(form_->canContinue());
		break;
	case Checking:
		skipRightBtn_->show();
		nextBtn_->hide();
		break;
	case Result:
		backBtn_->show();
		nextBtn_->setText(T("Wizard.Finish"));
		break;
	}
	describe(nextBtn_, nextBtn_->text());
	if (p == ConnectCode && userCode_.isEmpty()) {
		code_->setText(QStringLiteral("····-····"));
		openBrowser_->setEnabled(false);
		copyCode_->setEnabled(false);
	}
	// Short pages stay short.
	pages_->currentWidget()->adjustSize();
	pages_->setFixedHeight(pages_->currentWidget()->sizeHint().height());
	adjustSize();
	setAccessibleDescription(stepLabels_[step_]->accessibleName());
	focusMain();
}

void SetupWizard::focusMain()
{
	if (page_ == ConnectCode)
		openBrowser_->setFocus();
	else if (page_ == Key)
		form_->focusFirstField();
	else if (nextBtn_->isVisible())
		nextBtn_->setFocus();
	else if (skipRightBtn_->isVisible())
		skipRightBtn_->setFocus();
}

void SetupWizard::showEvent(QShowEvent *e)
{
	QDialog::showEvent(e);
	// Focus the main thing once the window is really there.
	QTimer::singleShot(0, this, &SetupWizard::focusMain);
}

void SetupWizard::startConnect()
{
	userCode_.clear();
	openUri_.clear();
	showPage(ConnectCode);
	BluFoxApi::instance().startDeviceLogin();
}

void SetupWizard::refreshConnected()
{
	const BluFoxApi &api = BluFoxApi::instance();
	const QString name = api.summary().displayName;
	connectedName_->setText(name.isEmpty() ? T("Wizard.Connected.Unknown") : name);
	connectedAvatar_->setPixmap(avatarPixmap(api.avatar(), name, 22, devicePixelRatioF()));
	connectedAvatar_->setVisible(!name.isEmpty());
}

void SetupWizard::refreshTiles()
{
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const Config &cfg = Config::instance();
	const qreal dpr = devicePixelRatioF();
	for (Tile &t : tiles_) {
		const bool isMain = t.platform == Platform::Twitch && main.streamConfigured &&
				    main.platform == Platform::Twitch;
		bool exists = false;
		for (const Destination &d : cfg.destinations)
			if (d.platform == t.platform)
				exists = true;
		QString sub;
		if (isMain)
			sub = T("Wizard.Pick.InObs");
		else if (exists)
			sub = T("Wizard.Pick.SetUp");
		t.sub->setText(sub);
		t.sub->setVisible(!sub.isEmpty());
		if (!t.button->property("initialised").toBool()) {
			const QSignalBlocker block(t.button);
			bool on = isMain;
			for (const Destination &d : cfg.destinations)
				if (d.platform == t.platform && d.startWithObs && d.enabled)
					on = true;
			t.button->setChecked(on);
			t.button->setProperty("initialised", true);
		}
		t.tick->setPixmap(tickPixmap(t.button->isChecked(), colors_, dpr));
		t.button->setAccessibleName(sub.isEmpty() ? platformName(t.platform)
							  : platformName(t.platform) + QStringLiteral(", ") + sub);
	}
}

void SetupWizard::pickNext()
{
	const MainStreamInfo main = OutputManager::instance().mainStream();
	Config &cfg = Config::instance();
	queue_.clear();
	for (const Tile &t : tiles_) {
		const bool isMain = t.platform == Platform::Twitch && main.streamConfigured &&
				    main.platform == Platform::Twitch;
		if (isMain) {
			// Twitch is OBS's own stream: nothing to type.
			cfg.mainWithGoLive = t.button->isChecked();
			continue;
		}
		if (t.button->isChecked()) {
			queue_.push_back(t.platform);
		} else {
			// Set up before, now not picked: it stays set up but sits out of
			// Go live (nothing is deleted here; Settings can remove it).
			for (Destination &d : cfg.destinations)
				if (d.platform == t.platform)
					d.startWithObs = false;
		}
	}
	cfg.save();
	OutputManager::instance().reloadConfig();
	queueIndex_ = 0;
	if (queue_.empty())
		setStep(Ready);
	else
		showKeyPage();
}

void SetupWizard::showKeyPage()
{
	const Platform p = queue_[queueIndex_];
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const Destination *existing = nullptr;
	for (const Destination &d : Config::instance().destinations)
		if (d.platform == p) {
			existing = &d;
			break;
		}
	QString note;
	if (p == Platform::Twitch)
		note = T("Wizard.Key.TwitchExtra");
	else if (p == Platform::Kick)
		note = T("Wizard.Key.Kick");
	(void)main;
	if (existing) {
		formId_ = existing->id;
		formIsNew_ = false;
		form_->setDestination(*existing, false, note);
	} else {
		const Destination d = newDestination(p);
		formId_ = d.id;
		formIsNew_ = true;
		form_->setDestination(d, true, note);
	}
	form_->applyTheme(colors_);
	showPage(Key);
}

void SetupWizard::saveKeyPage()
{
	if (!form_->validate()) {
		nextBtn_->setEnabled(form_->canContinue());
		return;
	}
	Destination d = form_->destination();
	d.startWithObs = true;
	d.enabled = true;
	std::string key = form_->takeKey();
	Config &cfg = Config::instance();
	if (formIsNew_) {
		cfg.destinations.push_back(d);
	} else if (Destination *old = cfg.find(d.id)) {
		*old = d;
	}
	if (!key.empty())
		cfg.setKey(d.id, key, this, [this](bool stored) {
			if (!stored)
				QMessageBox::warning(this, T("Wizard.Title"), T("Settings.SessionOnly"));
		});
	secrets::wipe(key);
	cfg.save();
	OutputManager::instance().reloadConfig();
	if (++queueIndex_ < queue_.size())
		showKeyPage();
	else
		setStep(Ready);
}

void SetupWizard::startCheck()
{
	SpeedTest &test = SpeedTest::instance();
	const SpeedTestBlock block = test.check();
	if (block != SpeedTestBlock::None) {
		showResult(false, SpeedResult(), QString(), block);
		return;
	}
	const int total = plannedTotalKbps(plannedLoads());
	checkDurationMs_ = speedTestDurationMs(speedTestLadder(total).size());
	checkText_->setText(T("Wizard.Check.Text").arg((checkDurationMs_ + 999) / 1000));
	checkStep_->clear();
	checkBar_->setValue(0);
	checkStartMs_ = QDateTime::currentMSecsSinceEpoch();
	showPage(Checking);
	// Twitch's bandwidth test mode: Twitch takes the video and shows it to no one.
	if (!test.start(total)) {
		showResult(false, SpeedResult(), QString(), test.check());
		return;
	}
	if (!reducedMotion())
		checkTicker_.start();
}

void SetupWizard::showResult(bool measured, SpeedResult result, const QString &failKey, SpeedTestBlock block)
{
	checkTicker_.stop();
	clearLayout(resultLayout_);
	lowerChoice_ = nullptr;
	lowerId_.clear();
	QWidget *pg = pageWidgets_[Result];
	Config &cfg = Config::instance();
	if (measured && result.verdict != SpeedVerdict::Failed && result.suggestedUploadKbps > 0) {
		cfg.uploadKbps = result.suggestedUploadKbps;
		// A clean run is a lower bound: the line may well be faster.
		cfg.uploadAtLeast = result.verdict == SpeedVerdict::AtLeast;
		cfg.save();
	}
	const std::vector<PlanLoad> plan = plannedLoads();
	std::vector<OutputLoad> loads;
	for (const PlanLoad &l : plan) {
		OutputLoad o;
		o.name = l.name.toStdString();
		o.platform = l.platform;
		o.videoKbps = l.video.bitrateKbps;
		o.audioKbps = l.audioKbps;
		o.isMain = l.id.isEmpty();
		o.height = l.video.height;
		loads.push_back(o);
	}
	const int total = plannedTotalKbps(plan);
	const int n = static_cast<int>(plan.size());
	const QString q = plan.empty() ? QString() : quality(plan.front().video);

	auto addChips = [&](const QString &lowerId, int lowerHeight) {
		auto *row = new QHBoxLayout();
		row->setSpacing(8);
		for (const PlanLoad &l : plan) {
			VideoSettings v = l.video;
			if (!lowerId.isEmpty() && l.id == lowerId)
				v.height = lowerHeight;
			row->addWidget(chip(l, quality(v), pg));
		}
		row->addStretch(1);
		resultLayout_->addLayout(row);
	};
	auto addHead = [&](const char *kind, const QString &title) {
		auto *mark = new BigMark(pg);
		mark->set(kind, colors_);
		resultLayout_->addWidget(mark);
		resultLayout_->addWidget(makeLabel(title, "h1", pg, true));
	};
	auto addTestAgain = [&](QWidget *parent, QBoxLayout *into) {
		auto *again = makeButton(T("Wizard.Result.TestAgain"), "quiet", 34, parent, QStringLiteral("refresh"));
		setTone(again, "ember");
		again->setIcon(lineIconSet(QStringLiteral("refresh"), colors_.emberText));
		connect(again, &QPushButton::clicked, this, [this] { startCheck(); });
		auto *row = new QHBoxLayout();
		row->addWidget(again);
		row->addStretch(1);
		into->addLayout(row);
	};
	// OBS's own stream to Twitch above Twitch's guidelines (e.g. 1440p60):
	// say so and open OBS's Settings. The plugin never changes OBS's settings.
	auto addTwitchNote = [&]() {
		if (plan.empty() || !plan.front().id.isEmpty() || plan.front().platform != Platform::Twitch)
			return;
		const MainStreamInfo main = OutputManager::instance().mainStream();
		if (!twitchMainAboveGuidelines(plan.front().video, main.enhancedBroadcasting))
			return;
		auto *note = new Notice(pg);
		note->set("warn", T("Twitch.Above.Title").arg(quality(plan.front().video)), T("Twitch.Above.Text"),
			  colors_);
		note->setToolTip(T("Twitch.Above.Tip"));
		note->setAccessibleDescription(T("Twitch.Above.Text") + QLatin1Char(' ') + T("Twitch.Above.Tip"));
		auto *open = makeButton(T("Main.OpenSettings"), "secondary", 34, note);
		open->setToolTip(T("Main.OpenSettings.Tip"));
		connect(open, &QPushButton::clicked, this, [] { openObsSettings(); });
		note->actions()->addWidget(open);
		note->actions()->addStretch(1);
		resultLayout_->addWidget(note);
	};

	if (!measured) {
		// No measurement: say why in a sentence, and finish anyway.
		QString why;
		if (!failKey.isEmpty())
			why = T(failKey);
		else
			switch (block) {
			case SpeedTestBlock::NoTwitch:
				why = T("Wizard.Result.NoTwitch");
				break;
			case SpeedTestBlock::NotTwitchHost:
				why = T("Wizard.Result.NotTwitchHost");
				break;
			case SpeedTestBlock::Live:
				why = T("Wizard.Result.Live");
				break;
			case SpeedTestBlock::None:
				why = T("Wizard.Result.Skipped");
				break;
			}
		addHead("info", failKey.isEmpty() ? T("Wizard.Result.Ready") : T("Wizard.Result.CheckFailed"));
		resultLayout_->addWidget(makeLabel(why, "p", pg, true));
		if (!plan.empty())
			addChips(QString(), 0);
		addTwitchNote();
		if (!failKey.isEmpty() || block == SpeedTestBlock::None)
			addTestAgain(pg, resultLayout_);
		addScenesOffer();
		showPage(Result);
		return;
	}

	// What the test showed. A clean run (AtLeast) only shows that the line
	// carried what the test sent: it is never a ceiling and never "too slow".
	// Only a run with drops or congestion (Limited) shows the line's limit.
	const bool atLeast = result.verdict == SpeedVerdict::AtLeast;
	const UploadBound bound = atLeast ? UploadBound::AtLeast : UploadBound::Measured;
	const SpeedMessage message = speedTestMessage(result, total);
	const UploadAssessment a = assessUpload(loads, result.measuredKbps, bound);
	const QString carried = mbitDown(result.measuredKbps);
	const QString needed = mbit(total);
	const bool fits = message == SpeedMessage::Handled || message == SpeedMessage::Fits;

	// 1. The upload, big: what the line carried.
	addHead(n == 0 || fits ? "ok" : (message == SpeedMessage::NotShown ? "info" : "warn"),
		atLeast ? T("Wizard.Result.Speed.AtLeast").arg(carried) : T("Wizard.Result.Speed.About").arg(carried));
	QString how;
	if (!atLeast)
		how = T("Wizard.Result.How.Limit").arg(carried);
	else if (result.reachedCeiling)
		how = T("Wizard.Result.How.Ceiling").arg(carried);
	else
		how = T("Wizard.Result.How.Encoder").arg(carried);
	resultLayout_->addWidget(makeLabel(how, "p", pg, true));
	resultLayout_->addWidget(makeLabel(SpeedTest::instance().source() == SpeedTestSource::BluFox
						   ? T("Wizard.Result.Method.BluFox")
						   : T("Wizard.Result.Method.Twitch"),
					   "note", pg, true));

	if (n == 0) {
		resultLayout_->addWidget(makeLabel(T("Wizard.Result.NoneOn"), "p", pg, true));
		addTestAgain(pg, resultLayout_);
		addScenesOffer();
		showPage(Result);
		return;
	}

	// 2. What each stream needs, and together.
	auto *box = new QFrame(pg);
	box->setObjectName(QStringLiteral("advBody"));
	auto *bl = new QVBoxLayout(box);
	bl->setContentsMargins(16, 14, 16, 14);
	bl->setSpacing(10);
	auto addRow = [&](const PlanLoad *l, const QString &key, const QString &value) {
		auto *row = new QHBoxLayout();
		row->setSpacing(8);
		if (l) {
			auto *logo = new QLabel(box);
			logo->setPixmap(platformTile(l->platform, 20, box->devicePixelRatioF()));
			row->addWidget(logo);
		}
		row->addWidget(makeLabel(key, l ? "detailKey" : "detailValue", box));
		row->addStretch(1);
		QLabel *v = makeLabel(value, "detailValue", box);
		v->setAccessibleName(key + QStringLiteral(": ") + value);
		row->addWidget(v);
		bl->addLayout(row);
	};
	bl->addWidget(makeLabel(T("Wizard.Result.Needs"), "note", box, true));
	for (const PlanLoad &l : plan)
		addRow(&l, T("Wizard.Result.Stream").arg(l.name, quality(l.video)),
		       T("Common.Mbps").arg(mbit(l.totalKbps())));
	if (n > 1)
		addRow(nullptr, T("Wizard.Result.Together"), T("Common.Mbps").arg(needed));
	// How much of the upload they use (of the lower bound, for a clean run).
	auto *bar = new QProgressBar(box);
	bar->setObjectName(QStringLiteral("meter"));
	bar->setTextVisible(false);
	bar->setRange(0, 100);
	bar->setValue(result.measuredKbps > 0
			      ? static_cast<int>(qBound<qint64>(qint64(0), qint64(total) * 100 / result.measuredKbps,
								qint64(100)))
			      : 0);
	bar->setAccessibleName(T("Wizard.Result.Share"));
	if (fits || message == SpeedMessage::Tight || message == SpeedMessage::TooSlow)
		setTone(bar, fits ? "ok" : "warn");
	bl->addWidget(bar);
	resultLayout_->addWidget(box);

	// 3. The verdict, with the room left (or what is missing).
	const int spare = result.measuredKbps - total;
	auto *verdict = new Notice(pg);
	bool testAgainInVerdict = false;
	if (fits) {
		const QString title = atLeast ? T("Wizard.Result.Spare.AtLeast").arg(mbitDown(qMax(0, spare)))
					      : T("Wizard.Result.Spare").arg(mbitDown(qMax(0, spare)));
		const QString text = n == 1 ? T("Wizard.Result.Spare.TextOne") : T("Wizard.Result.Spare.Text").arg(n);
		verdict->set("ok", title, text, colors_);
	} else if (message == SpeedMessage::NotShown) {
		verdict->set("info", T("Wizard.Result.NotShown"), T("Wizard.Result.NotShown.Text").arg(carried, needed),
			     colors_);
		auto *again = makeButton(T("Wizard.Result.TestAgain"), "secondary", 34, verdict);
		again->setIcon(lineIconSet(QStringLiteral("refresh"), colors_.text));
		connect(again, &QPushButton::clicked, this, [this] { startCheck(); });
		verdict->actions()->addWidget(again);
		verdict->actions()->addStretch(1);
		testAgainInVerdict = true;
	} else if (message == SpeedMessage::TooSlow && spare < 0) {
		verdict->set("warn", T("Wizard.Result.Short").arg(mbit(-spare)),
			     T("Wizard.Result.Short.Text").arg(carried), colors_);
	} else {
		// Tight, or too slow but not yet short: streams need room for spikes.
		verdict->set("warn", T("Wizard.Result.Tight").arg(mbitDown(qMax(0, spare))),
			     T("Wizard.Result.Tight.Text").arg(carried), colors_);
	}
	resultLayout_->addWidget(verdict);

	if (fits) {
		// Want a switched-off platform too? Say whether it would fit.
		for (const Destination &d : cfg.destinations) {
			if (d.startWithObs || !d.enabled)
				continue;
			OutputLoad extra;
			extra.videoKbps = d.bitrateKbps;
			extra.audioKbps = d.audioKbps;
			extra.height = d.height;
			std::vector<OutputLoad> withIt = loads;
			withIt.push_back(extra);
			const UploadAssessment w = assessUpload(withIt, result.measuredKbps, bound);
			if (w.verdict == UploadVerdict::Ok) {
				resultLayout_->addWidget(
					makeLabel(T("Wizard.Result.AlsoFits").arg(d.displayName()), "p", pg, true));
			} else {
				extra.height = 720;
				extra.videoKbps = recommendedBitrateKbps(d.platform, 720, 30);
				withIt.back() = extra;
				if (assessUpload(withIt, result.measuredKbps, bound).verdict == UploadVerdict::Ok)
					resultLayout_->addWidget(makeLabel(
						T("Wizard.Result.FitsAt720").arg(d.displayName()), "p", pg, true));
			}
			break;
		}
	} else if (a.suggestLowerIndex >= 0) {
		const PlanLoad &lower = plan[static_cast<size_t>(a.suggestLowerIndex)];
		lowerId_ = lower.id;
		lowerHeight_ = a.suggestHeight;
		lowerKbps_ = a.suggestBitrateKbps;
		resultLayout_->addWidget(makeLabel(
			T("Wizard.Result.Stutter").arg(lower.name, quality(lower.video).left(5)), "pStrong", pg, true));
		QStringList others;
		for (const PlanLoad &l : plan)
			if (l.id != lower.id)
				others << l.name;
		lowerChoice_ = new ChoiceCard(T("Wizard.Result.Lower").arg(lower.name).arg(a.suggestHeight),
					      T("Wizard.Result.Lower.Sub").arg(others.join(QStringLiteral(", ")), q),
					      pg);
		auto *keep = new ChoiceCard(T("Wizard.Result.Keep").arg(q), T("Wizard.Result.Keep.Sub"), pg);
		lowerChoice_->setColors(colors_);
		keep->setColors(colors_);
		auto *group = new QButtonGroup(pg);
		group->addButton(lowerChoice_);
		group->addButton(keep);
		lowerChoice_->setChecked(true); // the safe one
		resultLayout_->addWidget(lowerChoice_);
		resultLayout_->addWidget(keep);
	}
	addTwitchNote();
	if (!testAgainInVerdict)
		addTestAgain(pg, resultLayout_);
	addScenesOffer();
	showPage(Result);
}

// "No scenes yet?": offered once here, as a normal button, only while BluFox
// Live is available to the connection (hidden for everyone else).
void SetupWizard::addScenesOffer()
{
	if (connectOnly_ || !SceneBuilderDialog::available())
		return;
	QWidget *pg = pageWidgets_[Result];
	auto *box = new QFrame(pg);
	box->setObjectName(QStringLiteral("chip"));
	auto *row = new QHBoxLayout(box);
	row->setContentsMargins(14, 12, 14, 12);
	row->setSpacing(12);
	auto *fox = new QLabel(box);
	fox->setPixmap(foxMark(30, devicePixelRatioF()));
	fox->setFixedSize(30, 30);
	row->addWidget(fox);
	auto *text = new QVBoxLayout();
	text->setSpacing(2);
	text->addWidget(makeLabel(T("Wizard.Scenes.Title"), "pStrong", box));
	text->addWidget(makeLabel(T("Wizard.Scenes.Text"), "note", box, true));
	row->addLayout(text, 1);
	auto *build = makeButton(T("Menu.BuildScenes"), "secondary", 38, box);
	build->setIcon(lineIconSet(QStringLiteral("layers"), colors_.text));
	describe(build, T("Menu.BuildScenes"), T("Wizard.Scenes.Tip"));
	connect(build, &QPushButton::clicked, this, [this] {
		QWidget *parent = parentWidget();
		finish();
		SceneBuilderDialog::showBuilder(parent);
	});
	row->addWidget(build);
	resultLayout_->addWidget(box);
}

void SetupWizard::finish()
{
	Config &cfg = Config::instance();
	if (lowerChoice_ && lowerChoice_->isChecked() && !lowerId_.isEmpty()) {
		// Only changes BluFox's own output for that platform, never OBS.
		if (Destination *d = cfg.find(lowerId_)) {
			d->height = lowerHeight_;
			d->bitrateKbps = lowerKbps_;
			d->encoderMode = EncoderMode::Own;
		}
	}
	cfg.wizardDone = true;
	cfg.save();
	OutputManager::instance().reloadConfig();
	accept();
}

} // namespace blufox
