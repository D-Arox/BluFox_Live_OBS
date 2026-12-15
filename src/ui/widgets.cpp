// SPDX-License-Identifier: GPL-2.0-or-later
#include "widgets.hpp"
#include "i18n.hpp"

#include "../core/presets.hpp"
#include "../core/url.hpp"
#include "../multistream/canvas.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../secrets/credential_store.hpp"

#include <obs-frontend-api.h>
#include <obs.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QFontDatabase>
#include <QFormLayout>
#include <QMainWindow>
#include <QMessageBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPainter>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace blufox {

bool openHttpsLink(const QString &url)
{
	const QUrl u(url, QUrl::StrictMode);
	if (!u.isValid() || u.scheme() != QLatin1String("https") || u.host().isEmpty() || !u.userInfo().isEmpty())
		return false;
	return QDesktopServices::openUrl(u);
}

bool openObsSettings()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!main)
		return false;
	QAction *settings = main->findChild<QAction *>(QStringLiteral("action_Settings"));
	if (!settings)
		return false;
	settings->trigger();
	return true;
}

QString mainNeedText(MainStreamNeed need)
{
	switch (need) {
	case MainStreamNeed::SharesEncoder:
		return T("Need.SharesEncoder");
	case MainStreamNeed::StartsWithObs:
		return T("Need.StartsWithObs");
	case MainStreamNeed::None:
		break;
	}
	return QString();
}

bool offerOwnEncoder(const QString &id, QWidget *parent)
{
	Destination *d = Config::instance().find(id);
	if (!d)
		return false;
	QMessageBox box(QMessageBox::Information, T("Need.Title"), T("Need.SharesEncoder.Text").arg(d->displayName()),
			QMessageBox::Cancel, parent);
	QPushButton *own = box.addButton(T("Need.UseOwn"), QMessageBox::AcceptRole);
	QPushButton *settings = box.addButton(T("Main.OpenSettings"), QMessageBox::ActionRole);
	describe(own, T("Need.UseOwn"), T("Need.UseOwn.Tip"));
	describe(settings, T("Main.OpenSettings"), T("Main.OpenSettings.Tip"));
	box.setDefaultButton(own);
	box.exec();
	if (box.clickedButton() == settings) {
		openObsSettings();
		return false;
	}
	if (box.clickedButton() != own)
		return false;
	d = Config::instance().find(id); // the dialog ran an event loop
	if (!d)
		return false;
	d->encoderMode = EncoderMode::Own;
	Config::instance().save();
	OutputManager::instance().reloadConfig();
	return true;
}

bool confirmRemove(const QString &name, QWidget *parent)
{
	return QMessageBox::question(parent, T("Settings.Remove"), T("Settings.Remove.Confirm").arg(name),
				     QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

int defaultBitrateFor(Platform platform, int height)
{
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const int h = height > 0 ? height : main.configured.height;
	return defaultBitrateKbps(platform, h, main.configured.fps, main.configured.bitrateKbps);
}

QString extraEncoderLoadText(const QVector<Destination> &destinations)
{
	OutputManager &om = OutputManager::instance();
	const MainStreamInfo main = om.mainStream();
	std::vector<EncoderLoadInput> inputs;
	for (const Destination &d : destinations) {
		if (!d.enabled)
			continue;
		const EncoderDecision dec = om.previewDecision(d, main);
		EncoderLoadInput in;
		in.name = d.displayName().toStdString();
		in.sharesMain = dec.choice == EncoderChoice::ShareMain;
		in.hardware = isHardwareEncoderId(d.encoderId.toStdString());
		in.video = dec.effective;
		inputs.push_back(in);
	}
	const std::vector<EncoderLoad> loads = estimateExtraEncoderLoad(main.configured, inputs);
	if (loads.empty())
		return inputs.empty() ? QString() : T("Load.AllShared");
	QStringList parts;
	for (const EncoderLoad &l : loads)
		parts << T("Load.Item")
				 .arg(QString::fromStdString(l.name))
				 .arg(l.percentOfMain)
				 .arg(l.hardware ? T("Load.Gpu") : T("Load.Cpu"));
	return T("Load.Intro").arg(parts.join(QStringLiteral("; ")));
}

// ---------------------------------------------------------------------------

StatusDot::StatusDot(QWidget *parent) : QWidget(parent)
{
	setFixedSize(10, 10);
	setAttribute(Qt::WA_TransparentForMouseEvents);
}

void StatusDot::setColor(const QColor &c)
{
	color_ = c;
	update();
}

void StatusDot::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(color_);
	p.drawEllipse(rect().adjusted(1, 1, -1, -1));
}

// ---------------------------------------------------------------------------

Banner::Banner(QWidget *parent) : QFrame(parent)
{
	setObjectName(QStringLiteral("blufoxBanner"));
	setFrameShape(QFrame::StyledPanel);
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(8, 6, 6, 6);
	text_ = new QLabel(this);
	text_->setWordWrap(true);
	text_->setTextFormat(Qt::PlainText);
	text_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	action_ = new QPushButton(this);
	action_->setFocusPolicy(Qt::StrongFocus);
	row->addWidget(text_, 1);
	row->addWidget(action_);
	connect(action_, &QPushButton::clicked, this, [this] {
		// A copy: the action usually changes settings, which refreshes the
		// dock and replaces callback_ while it is still running.
		const std::function<void()> callback = callback_;
		if (callback)
			callback();
	});
	setAccessibleName(T("Banner.Name"));
	hide();
}

void Banner::show(const QString &text, const QString &actionText, std::function<void()> action)
{
	text_->setText(text);
	text_->setToolTip(text);
	action_->setText(actionText);
	action_->setAccessibleName(actionText);
	action_->setToolTip(text + QStringLiteral(" – ") + actionText);
	action_->setVisible(!actionText.isEmpty());
	callback_ = std::move(action);
	setAccessibleDescription(text);
	QFrame::show();
}

void Banner::applyTheme(const ThemeColors &c)
{
	setStyleSheet(QStringLiteral("QFrame#blufoxBanner { border: 1px solid %1; border-left: 4px solid %1;"
				     " border-radius: 4px; }")
			      .arg(c.warn.name()));
}

// ---------------------------------------------------------------------------

DeviceCodePanel::DeviceCodePanel(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	intro_ = new QLabel(T("SignIn.Intro"), this);
	intro_->setWordWrap(true);
	code_ = new QLabel(this);
	QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	mono.setPointSizeF(mono.pointSizeF() * 1.8);
	mono.setBold(true);
	code_->setFont(mono);
	code_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
	code_->setFocusPolicy(Qt::StrongFocus);
	expiry_ = new QLabel(this);
	where_ = new QLabel(this);
	where_->setWordWrap(true);
	where_->setTextFormat(Qt::PlainText);
	error_ = new QLabel(this);
	error_->setWordWrap(true);
	error_->hide();

	open_ = new QPushButton(T("SignIn.OpenBrowser"), this);
	copy_ = new QPushButton(T("SignIn.CopyCode"), this);
	cancel_ = new QPushButton(T("Common.Cancel"), this);
	describe(open_, T("SignIn.OpenBrowser"), T("SignIn.OpenBrowser.Tip"));
	describe(copy_, T("SignIn.CopyCode"));
	describe(cancel_, T("Common.Cancel"), T("SignIn.Cancel.Tip"));
	auto *buttons = new QHBoxLayout();
	buttons->addWidget(open_);
	buttons->addWidget(copy_);
	buttons->addStretch(1);
	buttons->addWidget(cancel_);

	layout->addWidget(intro_);
	layout->addWidget(new QLabel(T("SignIn.YourCode"), this));
	layout->addWidget(code_);
	layout->addWidget(expiry_);
	layout->addWidget(where_);
	layout->addWidget(error_);
	layout->addLayout(buttons);

	countdown_.setInterval(1000);
	connect(&countdown_, &QTimer::timeout, this, &DeviceCodePanel::tick);

	connect(open_, &QPushButton::clicked, this, [this] { openHttpsLink(openUri_); });
	connect(copy_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(userCode_); });
	connect(cancel_, &QPushButton::clicked, this, [this] {
		BluFoxApi::instance().cancelDeviceLogin();
		countdown_.stop();
		emit finished(false);
	});

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::deviceCodeReady, this,
		[this](const QString &userCode, const QString &uri, const QString &openUri, int expiresIn) {
			userCode_ = userCode;
			uri_ = uri;
			openUri_ = openUri;
			code_->setText(userCode);
			code_->setAccessibleName(T("SignIn.YourCode") + QStringLiteral(" ") + userCode);
			where_->setText(T("SignIn.Where").arg(QUrl(uri).host() + QUrl(uri).path()));
			expiresAtMs_ = QDateTime::currentMSecsSinceEpoch() + qint64(expiresIn) * 1000;
			open_->setEnabled(true);
			copy_->setEnabled(true);
			error_->hide();
			tick();
			countdown_.start();
		});
	connect(&api, &BluFoxApi::deviceLoginFinished, this, [this](bool ok, const QString &errorKey) {
		countdown_.stop();
		if (ok) {
			emit finished(true);
			return;
		}
		error_->setText(T(errorKey));
		error_->show();
		open_->setEnabled(false);
		copy_->setEnabled(false);
	});
}

void DeviceCodePanel::begin()
{
	code_->setText(QStringLiteral("····-····"));
	expiry_->clear();
	where_->clear();
	error_->hide();
	open_->setEnabled(false);
	copy_->setEnabled(false);
	BluFoxApi::instance().startDeviceLogin();
}

void DeviceCodePanel::tick()
{
	const qint64 left = (expiresAtMs_ - QDateTime::currentMSecsSinceEpoch()) / 1000;
	expiry_->setText(T("SignIn.Expires").arg(QString::fromStdString(formatDuration(left))));
	if (left <= 0)
		countdown_.stop();
}

void DeviceCodePanel::applyTheme(const ThemeColors &c)
{
	makePrimary(open_, c);
	makeMuted(expiry_, c);
	makeMuted(intro_, c);
	error_->setStyleSheet(QStringLiteral("color: %1;").arg(c.text.name()));
}

// ---------------------------------------------------------------------------

PlatformPicker::PlatformPicker(QWidget *parent) : QWidget(parent)
{
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *grid = new QGridLayout();
	outer->addLayout(grid);
	outer->addStretch(1);
	int i = 0;
	for (Platform p : allPlatforms()) {
		const QString name = p == Platform::Custom ? T("Platform.Custom")
							   : QString::fromUtf8(platformInfo(p).displayName);
		auto *button = new QPushButton(platformIcon(p), name, this);
		button->setIconSize(QSize(32, 32));
		button->setMinimumHeight(56);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		describe(button, T("Picker.Add").arg(name));
		connect(button, &QPushButton::clicked, this, [this, p] { emit picked(p); });
		grid->addWidget(button, i / 2, i % 2);
		++i;
	}
}

// ---------------------------------------------------------------------------

DestinationForm::DestinationForm(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	auto *header = new QHBoxLayout();
	icon_ = new QLabel(this);
	title_ = new QLabel(this);
	QFont f = title_->font();
	f.setPointSizeF(f.pointSizeF() * 1.25);
	f.setBold(true);
	title_->setFont(f);
	header->addWidget(icon_);
	header->addWidget(title_, 1);
	layout->addLayout(header);

	notice_ = new QLabel(this);
	notice_->setWordWrap(true);
	layout->addWidget(notice_);

	auto *form = new QFormLayout();
	name_ = new QLineEdit(this);
	nameLabel_ = new QLabel(T("Form.Name"), this);
	nameLabel_->setBuddy(name_);
	describe(name_, T("Form.Name"), T("Form.Name.Tip"));
	form->addRow(nameLabel_, name_);

	server_ = new QLineEdit(this);
	describe(server_, T("Form.Server"), T("Form.Server.Tip"));
	auto *serverLabel = new QLabel(T("Form.Server"), this);
	serverLabel->setBuddy(server_);
	form->addRow(serverLabel, server_);

	key_ = new QLineEdit(this);
	key_->setEchoMode(QLineEdit::Password);
	key_->setInputMethodHints(Qt::ImhSensitiveData | Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
	describe(key_, T("Form.Key"), T("Form.Key.Tip"));
	showKey_ = new QToolButton(this);
	showKey_->setText(T("Form.ShowKey"));
	showKey_->setCheckable(true);
	showKey_->setFocusPolicy(Qt::StrongFocus);
	describe(showKey_, T("Form.ShowKey"), T("Form.ShowKey.Tip"));
	connect(showKey_, &QToolButton::toggled, this, [this](bool on) {
		key_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
		showKey_->setText(on ? T("Form.HideKey") : T("Form.ShowKey"));
	});
	auto *keyRow = new QHBoxLayout();
	keyRow->addWidget(key_, 1);
	keyRow->addWidget(showKey_);
	auto *keyLabel = new QLabel(T("Form.Key"), this);
	keyLabel->setBuddy(key_);
	form->addRow(keyLabel, keyRow);

	help_ = new QPushButton(T("Form.WhereKey"), this);
	help_->setFlat(true);
	help_->setCursor(Qt::PointingHandCursor);
	describe(help_, T("Form.WhereKey"), T("Form.WhereKey.Tip"));
	connect(help_, &QPushButton::clicked, this,
		[this] { openHttpsLink(QString::fromUtf8(platformInfo(original_.platform).keyHelpUrl)); });
	form->addRow(QString(), help_);

	keyNote_ = new QLabel(T("Form.KeyNote"), this);
	keyNote_->setWordWrap(true);
	form->addRow(QString(), keyNote_);

	startWithObs_ = new QCheckBox(T("Form.StartWithObs"), this);
	describe(startWithObs_, T("Form.StartWithObs"), T("Form.StartWithObs.Tip"));
	form->addRow(QString(), startWithObs_);
	layout->addLayout(form);

	advancedToggle_ = new QToolButton(this);
	advancedToggle_->setText(T("Form.Advanced"));
	advancedToggle_->setCheckable(true);
	advancedToggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	advancedToggle_->setArrowType(Qt::RightArrow);
	advancedToggle_->setAutoRaise(true);
	advancedToggle_->setFocusPolicy(Qt::StrongFocus);
	describe(advancedToggle_, T("Form.Advanced"), T("Form.Advanced.Tip"));
	layout->addWidget(advancedToggle_);

	advanced_ = new QWidget(this);
	auto *adv = new QFormLayout(advanced_);
	adv->setContentsMargins(16, 0, 0, 0);
	mode_ = new QComboBox(advanced_);
	mode_->addItem(T("Encoder.Auto"), static_cast<int>(EncoderMode::Auto));
	mode_->addItem(T("Encoder.Share"), static_cast<int>(EncoderMode::Share));
	mode_->addItem(T("Encoder.Own"), static_cast<int>(EncoderMode::Own));
	describe(mode_, T("Form.EncoderMode"), T("Form.EncoderMode.Tip"));
	encoder_ = new QComboBox(advanced_);
	describe(encoder_, T("Form.Encoder"), T("Form.Encoder.Tip"));
	resolution_ = new QComboBox(advanced_);
	describe(resolution_, T("Form.Resolution"));
	bitrate_ = new QSpinBox(advanced_);
	bitrate_->setRange(500, 51000);
	bitrate_->setSingleStep(500);
	bitrate_->setSuffix(QStringLiteral(" kbps"));
	describe(bitrate_, T("Form.Bitrate"), T("Form.Bitrate.Tip"));
	audio_ = new QSpinBox(advanced_);
	audio_->setRange(64, 320);
	audio_->setSingleStep(32);
	audio_->setSuffix(QStringLiteral(" kbps"));
	describe(audio_, T("Form.AudioBitrate"));
	audioTrack_ = new QComboBox(advanced_);
	for (int t = 1; t <= 6; ++t)
		audioTrack_->addItem(T("Form.AudioTrack.Item").arg(t), t);
	describe(audioTrack_, T("Form.AudioTrack"), T("Form.AudioTrack.Tip"));
	delay_ = new QSpinBox(advanced_);
	delay_->setRange(0, 3600);
	delay_->setSuffix(QStringLiteral(" s"));
	delay_->setSpecialValueText(T("Form.Delay.None"));
	describe(delay_, T("Form.Delay"), T("Form.Delay.Tip"));
	canvas_ = new QComboBox(advanced_);
	describe(canvas_, T("Form.Canvas"), T("Form.Canvas.Tip"));
	adv->addRow(T("Form.Canvas"), canvas_);
	adv->addRow(T("Form.EncoderMode"), mode_);
	adv->addRow(T("Form.Encoder"), encoder_);
	adv->addRow(T("Form.Resolution"), resolution_);
	adv->addRow(T("Form.Bitrate"), bitrate_);
	adv->addRow(T("Form.AudioBitrate"), audio_);
	adv->addRow(T("Form.AudioTrack"), audioTrack_);
	adv->addRow(T("Form.Delay"), delay_);
	advanced_->hide();
	layout->addWidget(advanced_);
	connect(advancedToggle_, &QToolButton::toggled, this, [this](bool on) {
		advanced_->setVisible(on);
		advancedToggle_->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
	});
	auto updateEnabled = [this] {
		const bool otherCanvas = !canvas_->currentData().toString().isEmpty();
		mode_->setEnabled(!otherCanvas);
		const bool share = !otherCanvas && mode_->currentData().toInt() == static_cast<int>(EncoderMode::Share);
		encoder_->setEnabled(!share);
		resolution_->setEnabled(!share);
		bitrate_->setEnabled(!share);
	};
	connect(mode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, updateEnabled);
	connect(resolution_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
		&DestinationForm::updateBitrateHint);
	connect(bitrate_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] {
		if (!settingBitrate_)
			bitrateTouched_ = true;
	});
	connect(canvas_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, updateEnabled] {
		fillResolutions();
		updateEnabled();
	});

	error_ = new QLabel(this);
	error_->setWordWrap(true);
	error_->setAccessibleName(T("Form.Problem"));
	error_->hide();
	layout->addWidget(error_);

	auto *buttons = new QHBoxLayout();
	buttons->addStretch(1);
	cancel_ = new QPushButton(T("Common.Cancel"), this);
	save_ = new QPushButton(T("Common.Save"), this);
	describe(cancel_, T("Common.Cancel"));
	describe(save_, T("Common.Save"));
	buttons->addWidget(cancel_);
	buttons->addWidget(save_);
	layout->addLayout(buttons);

	connect(cancel_, &QPushButton::clicked, this, [this] {
		key_->clear();
		emit cancelled();
	});
	connect(save_, &QPushButton::clicked, this, [this] {
		if (validate())
			emit accepted();
	});
	connect(key_, &QLineEdit::returnPressed, save_, &QPushButton::click);
	connect(server_, &QLineEdit::returnPressed, save_, &QPushButton::click);

	applyTheme(themeColors(palette()));
}

void DestinationForm::fillEncoders()
{
	encoder_->clear();
	const PlatformInfo &info = platformInfo(original_.platform);
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); ++i) {
		if (obs_get_encoder_type(id) != OBS_ENCODER_VIDEO)
			continue;
		const uint32_t caps = obs_get_encoder_caps(id);
		if (caps & (OBS_ENCODER_CAP_DEPRECATED | OBS_ENCODER_CAP_INTERNAL))
			continue;
		const char *codec = obs_get_encoder_codec(id);
		if (!codec || std::find(info.codecs.begin(), info.codecs.end(), codec) == info.codecs.end())
			continue;
		encoder_->addItem(QString::fromUtf8(obs_encoder_get_display_name(id)), QString::fromUtf8(id));
	}
	if (encoder_->count() == 0)
		encoder_->addItem(QStringLiteral("x264"), QStringLiteral("obs_x264"));
	const int idx = encoder_->findData(original_.encoderId);
	encoder_->setCurrentIndex(idx >= 0 ? idx : 0);
}

void DestinationForm::fillResolutions()
{
	const int keep = resolution_->currentData().isValid() ? resolution_->currentData().toInt() : original_.height;
	resolution_->clear();
	obs_video_info ovi = {};
	int base = obs_get_video_info(&ovi) ? static_cast<int>(ovi.output_height) : 1080;
	CanvasInfo canvas;
	if (canvas_ && !canvas_->currentData().toString().isEmpty() &&
	    findCanvas(canvas_->currentData().toString(), &canvas) && canvas.height > 0)
		base = canvas.height;
	const int heights[] = {base, 1920, 1440, 1280, 1080, 936, 720, 480};
	for (int h : heights) {
		if (h > base || resolution_->findData(h) >= 0)
			continue;
		const QString label = h == base ? T("Form.Resolution.Same").arg(h) : QStringLiteral("%1p").arg(h);
		resolution_->addItem(label, h);
	}
	int idx = resolution_->findData(keep);
	resolution_->setCurrentIndex(idx >= 0 ? idx : 0);
}

void DestinationForm::fillCanvases()
{
	QSignalBlocker block(canvas_);
	canvas_->clear();
	canvas_->addItem(T("Form.Canvas.Main"), QString());
	for (const CanvasInfo &c : listOtherCanvases())
		canvas_->addItem(QStringLiteral("%1 (%2×%3)").arg(c.name).arg(c.width).arg(c.height), c.uuid);
	if (!original_.canvasUuid.isEmpty() && canvas_->findData(original_.canvasUuid) < 0)
		canvas_->addItem(T("Error.CanvasMissing"), original_.canvasUuid);
	canvas_->setCurrentIndex(qMax(0, canvas_->findData(original_.canvasUuid)));
	canvas_->setEnabled(canvas_->count() > 1);
	if (!canvasApiAvailable())
		canvas_->setToolTip(T("Form.Canvas.Unavailable"));
}

void DestinationForm::setDestination(const Destination &d, bool isNew)
{
	original_ = d;
	isNew_ = isNew;
	updateForPlatform();
	name_->setText(d.name);
	server_->setText(d.server);
	key_->clear();
	showKey_->setChecked(false);
	const bool stored = !isNew && Config::instance().hasKey(d.id);
	key_->setPlaceholderText(stored ? T("Form.KeyStored") : T("Form.KeyPlaceholder"));
	startWithObs_->setChecked(d.startWithObs);
	mode_->setCurrentIndex(mode_->findData(static_cast<int>(d.encoderMode)));
	fillEncoders();
	fillCanvases();
	resolution_->clear();
	fillResolutions();
	settingBitrate_ = true;
	bitrate_->setValue(d.bitrateKbps);
	settingBitrate_ = false;
	bitrateTouched_ = !isNew;
	audio_->setValue(d.audioKbps);
	audioTrack_->setCurrentIndex(qMax(0, audioTrack_->findData(d.audioTrack)));
	delay_->setValue(d.delaySeconds);
	emit canvas_->currentIndexChanged(canvas_->currentIndex());
	advancedToggle_->setChecked(false);
	error_->hide();
	save_->setText(isNew ? T("Common.Add") : T("Common.Save"));
	describe(save_, save_->text());
}

void DestinationForm::updateBitrateHint()
{
	if (!resolution_->currentData().isValid())
		return;
	const Destination d = destination();
	const VideoSettings wanted = OutputManager::instance().wantedSettings(d);
	const PlatformInfo &info = platformInfo(d.platform);
	const QString name = d.platform == Platform::Custom ? T("Platform.Custom")
							    : QString::fromUtf8(info.displayName);
	const int suggested = recommendedBitrateKbps(d.platform, wanted.height, wanted.fps);
	describe(bitrate_, T("Form.Bitrate"),
		 T("Form.Bitrate.Suggested")
			 .arg(wanted.height)
			 .arg(wanted.fps)
			 .arg(name)
			 .arg(suggested)
			 .arg(info.maxBitrateKbps));
	// A new platform follows the suggestion until the bitrate is changed by hand.
	if (isNew_ && !bitrateTouched_) {
		settingBitrate_ = true;
		bitrate_->setValue(d.canvasUuid.isEmpty() ? defaultBitrateFor(d.platform, wanted.height) : suggested);
		settingBitrate_ = false;
	}
}

void DestinationForm::updateForPlatform()
{
	const PlatformInfo &info = platformInfo(original_.platform);
	const QString name = original_.platform == Platform::Custom ? T("Platform.Custom")
								    : QString::fromUtf8(info.displayName);
	icon_->setPixmap(platformIcon(original_.platform).pixmap(28, 28));
	icon_->setAccessibleName(name);
	title_->setText(name);
	const bool custom = original_.platform == Platform::Custom;
	name_->setVisible(custom);
	nameLabel_->setVisible(custom);
	help_->setVisible(info.keyHelpUrl[0] != '\0');
	server_->setPlaceholderText(original_.platform == Platform::Kick ? T("Form.Server.KickPlaceholder")
									 : QStringLiteral("rtmps://"));

	twitchIsMain_ = isNew_ && original_.platform == Platform::Twitch &&
			OutputManager::instance().mainStream().platform == Platform::Twitch;
	if (twitchIsMain_) {
		notice_->setText(T("Form.TwitchIsMain"));
		notice_->show();
	} else if (original_.platform == Platform::Twitch) {
		notice_->setText(T("Form.TwitchExtra"));
		notice_->show();
	} else {
		notice_->hide();
	}
	for (QWidget *w :
	     {static_cast<QWidget *>(server_), static_cast<QWidget *>(key_), static_cast<QWidget *>(showKey_),
	      static_cast<QWidget *>(startWithObs_), static_cast<QWidget *>(advancedToggle_)})
		w->setEnabled(!twitchIsMain_);
	save_->setEnabled(!twitchIsMain_);
}

bool DestinationForm::validate()
{
	const PlatformInfo &info = platformInfo(original_.platform);
	QString problem;
	switch (validateIngestUrl(server_->text().toStdString(), info.requiresSecure)) {
	case IngestUrlStatus::Ok:
	case IngestUrlStatus::OkInsecure:
		break;
	case IngestUrlStatus::Empty:
		problem = T("Form.Error.ServerEmpty");
		break;
	case IngestUrlStatus::LooksLikeKey:
		problem = T("Form.Error.ServerIsKey");
		break;
	case IngestUrlStatus::NeedsSecure:
		problem = T("Form.Error.NeedsRtmps").arg(QString::fromUtf8(info.displayName));
		break;
	case IngestUrlStatus::BadScheme:
	case IngestUrlStatus::Malformed:
		problem = T("Form.Error.ServerInvalid");
		break;
	}
	if (problem.isEmpty() && key_->text().trimmed().isEmpty() &&
	    (isNew_ || !Config::instance().hasKey(original_.id)))
		problem = T("Form.Error.KeyEmpty");
	const std::string typedKey = key_->text().toStdString();
	KeyCheck keyCheck = KeyCheck::Ok;
	if (problem.isEmpty() && !typedKey.empty()) {
		keyCheck = checkStreamKey(original_.platform, typedKey);
		switch (keyCheck) {
		case KeyCheck::LooksLikeUrl:
			problem = T("Form.Error.KeyIsServer");
			break;
		case KeyCheck::HasWhitespace:
			problem = T("Form.Error.KeySpaces");
			break;
		case KeyCheck::TooLong:
			problem = T("Form.Error.KeyTooLong");
			break;
		default:
			break;
		}
	}

	if (!problem.isEmpty()) {
		error_->setText(problem);
		error_->show();
		error_->setFocus();
		return false;
	}
	error_->hide();

	// Warnings: the user may know better (formats change), so ask instead of block.
	QStringList warnings;
	if (keyCheck == KeyCheck::UnexpectedShape)
		warnings << T("Form.Warn.KeyShape").arg(QString::fromUtf8(info.displayName));
	if (checkServerHost(original_.platform, server_->text().toStdString()) == ServerHostCheck::UnexpectedHost)
		warnings << T("Form.Warn.ServerHost").arg(QString::fromUtf8(info.displayName));
	if (warnInsecureServer(original_.platform, server_->text().toStdString()))
		warnings << T("Form.Warn.Insecure");
	if (!warnings.isEmpty() &&
	    QMessageBox::warning(this, T("Form.Warn.Title"), warnings.join(QStringLiteral("\n\n")),
				 QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Save)
		return false;
	return true;
}

Destination DestinationForm::destination() const
{
	Destination d = original_;
	d.name = name_->text().trimmed().left(40);
	d.server = server_->text().trimmed();
	d.startWithObs = startWithObs_->isChecked();
	d.encoderMode = static_cast<EncoderMode>(mode_->currentData().toInt());
	d.encoderId = encoder_->currentData().toString();
	d.height = resolution_->currentData().toInt();
	d.bitrateKbps = bitrate_->value();
	d.audioKbps = audio_->value();
	d.audioTrack = audioTrack_->currentData().toInt();
	d.delaySeconds = delay_->value();
	d.canvasUuid = canvas_->currentData().toString();
	if (!d.canvasUuid.isEmpty())
		d.encoderMode = EncoderMode::Own;
	return d;
}

std::string DestinationForm::takeKey()
{
	std::string key = key_->text().trimmed().toStdString();
	key_->clear();
	return key;
}

void DestinationForm::applyTheme(const ThemeColors &c)
{
	makePrimary(save_, c);
	makeMuted(keyNote_, c);
	makeMuted(notice_, c);
	help_->setStyleSheet(QStringLiteral("QPushButton { color: %1; text-decoration: underline; border: none;"
					    " background: transparent; text-align: left; padding: 0; }"
					    "QPushButton:focus { outline: 1px dotted %1; }")
				     .arg(c.text.name()));
	error_->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(c.text.name()));
}

void DestinationForm::focusFirstField()
{
	if (twitchIsMain_)
		cancel_->setFocus();
	else if (server_->text().isEmpty())
		server_->setFocus();
	else
		key_->setFocus();
}

// ---------------------------------------------------------------------------

DestinationDialog::DestinationDialog(const Destination *existing, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(existing ? T("Dialog.EditPlatform") : T("Dialog.AddPlatform"));
	setWindowIcon(logoIcon());
	auto *layout = new QVBoxLayout(this);
	auto *stack = new QStackedWidget(this);
	picker_ = new PlatformPicker(stack);
	form_ = new DestinationForm(stack);
	stack->addWidget(picker_);
	stack->addWidget(form_);
	layout->addWidget(stack);
	setMinimumWidth(460);

	connect(picker_, &PlatformPicker::picked, this, [this, stack](Platform p) {
		Destination d;
		d.id = Config::newId();
		d.platform = p;
		d.server = QString::fromUtf8(platformInfo(p).defaultServer);
		const MainStreamInfo main = OutputManager::instance().mainStream();
		// Simple by default: the main stream's resolution, and a bitrate the
		// platform recommends for it (the main stream's own when that is
		// good enough, so the encoder can be shared).
		d.height = main.configured.height;
		d.bitrateKbps = defaultBitrateFor(p, d.height);
		d.audioKbps = main.audioKbps;
		d.audioTrack = main.audioTrack;
		form_->setDestination(d, true);
		stack->setCurrentWidget(form_);
		form_->focusFirstField();
	});
	connect(form_, &DestinationForm::accepted, this, &QDialog::accept);
	connect(form_, &DestinationForm::cancelled, this, &QDialog::reject);

	if (existing) {
		form_->setDestination(*existing, false);
		stack->setCurrentWidget(form_);
	} else {
		stack->setCurrentWidget(picker_);
	}
}

} // namespace blufox
