// SPDX-License-Identifier: GPL-2.0-or-later
#include "widgets.hpp"
#include "i18n.hpp"

#include "../core/presets.hpp"
#include "../core/url.hpp"
#include "../multistream/canvas.hpp"
#include "../multistream/output_manager.hpp"
#include "../secrets/credential_store.hpp"

#include <obs-frontend-api.h>
#include <obs.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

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

int defaultBitrateFor(Platform platform, int height)
{
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const int h = height > 0 ? height : main.configured.height;
	return defaultBitrateKbps(platform, h, main.configured.fps, main.configured.bitrateKbps);
}

Destination newDestination(Platform p)
{
	Destination d;
	d.id = Config::newId();
	d.platform = p;
	d.server = QString::fromUtf8(platformInfo(p).defaultServer);
	const MainStreamInfo main = OutputManager::instance().mainStream();
	// Simple by default: OBS's resolution, and a bitrate the platform
	// recommends for it (OBS's own when that is good enough, so the encoder
	// can be shared).
	d.height = main.configured.height > 0 ? main.configured.height : 1080;
	d.bitrateKbps = defaultBitrateFor(p, d.height);
	d.audioKbps = main.audioKbps;
	d.audioTrack = main.audioTrack;
	return d;
}

QString platformName(Platform p)
{
	return p == Platform::Custom ? T("Platform.Custom") : QString::fromUtf8(platformInfo(p).displayName);
}

// ---------------------------------------------------------------------------

namespace {

QPushButton *pasteButton(QWidget *parent, Field *into)
{
	auto *b = makeButton(T("Form.Paste"), "secondary", 32, parent, QStringLiteral("paste"));
	describe(b, T("Form.Paste"), T("Form.Paste.Tip"));
	QObject::connect(b, &QPushButton::clicked, into, [into] {
		const QString text = QApplication::clipboard()->text().trimmed();
		if (text.isEmpty())
			return;
		into->setStoredMode(false);
		into->edit()->setText(text);
		into->edit()->setFocus();
	});
	return b;
}

QLabel *smallLabel(const QString &text, QWidget *parent)
{
	return makeLabel(text, "fieldLabel", parent);
}

} // namespace

PlatformForm::PlatformForm(Mode mode, QWidget *parent) : QWidget(parent), mode_(mode)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(16);

	auto *head = new QHBoxLayout();
	head->setSpacing(12);
	logo_ = new QLabel(this);
	logo_->setFixedSize(40, 40);
	auto *names = new QVBoxLayout();
	names->setSpacing(2);
	title_ = makeLabel(QString(), "h1", this);
	note_ = makeLabel(QString(), "subName", this, true);
	names->addWidget(title_);
	names->addWidget(note_);
	head->addWidget(logo_, 0, Qt::AlignVCenter);
	head->addLayout(names, 1);
	layout->addLayout(head);

	name_ = new Field(T("Form.Name"), this);
	name_->edit()->setMaxLength(40);
	layout->addWidget(name_);

	serverSlotTop_ = new QWidget(this);
	auto *topSlot = new QVBoxLayout(serverSlotTop_);
	topSlot->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(serverSlotTop_);
	server_ = new Field(T("Form.Server"), serverSlotTop_);
	server_->setMono(true);
	pasteServer_ = pasteButton(server_, server_);
	server_->setTrailing(pasteServer_);
	topSlot->addWidget(server_);

	key_ = new Field(T("Form.Key"), this);
	key_->edit()->setEchoMode(QLineEdit::Password);
	key_->edit()->setInputMethodHints(Qt::ImhSensitiveData | Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
	pasteKey_ = pasteButton(key_, key_);
	key_->setTrailing(pasteKey_);
	replaceKey_ = makeButton(T("Form.Replace"), "secondary", 32, key_);
	describe(replaceKey_, T("Form.Replace"), T("Form.Replace.Tip"));
	key_->setTrailing(replaceKey_);
	connect(replaceKey_, &QPushButton::clicked, this, [this] {
		key_->setStoredMode(false);
		replaceKey_->hide();
		pasteKey_->show();
		key_->edit()->setPlaceholderText(T("Form.Key.New"));
		key_->edit()->setFocus();
	});
	layout->addWidget(key_);

	help_ = makeButton(QString(), "link", 24, this, QStringLiteral("ext"));
	help_->setLayoutDirection(Qt::RightToLeft); // the arrow after the words
	connect(help_, &QPushButton::clicked, this,
		[this] { openHttpsLink(QString::fromUtf8(platformInfo(original_.platform).keyHelpUrl)); });
	auto *helpRow = new QHBoxLayout();
	helpRow->addWidget(help_);
	helpRow->addStretch(1);
	layout->addLayout(helpRow);

	advancedToggle_ = new Disclosure(T("Form.Advanced"), this);
	layout->addWidget(advancedToggle_);
	advanced_ = new QFrame(this);
	advanced_->setObjectName(QStringLiteral("advBody"));
	advancedLayout_ = new QVBoxLayout(advanced_);
	advancedLayout_->setContentsMargins(16, 14, 16, 14);
	advancedLayout_->setSpacing(14);
	serverSlotAdvanced_ = new QWidget(advanced_);
	auto *advSlot = new QVBoxLayout(serverSlotAdvanced_);
	advSlot->setContentsMargins(0, 0, 0, 0);
	advancedLayout_->addWidget(serverSlotAdvanced_);
	auto *qualityBox = new QVBoxLayout();
	qualityBox->setSpacing(7);
	auto *qualityLabel = smallLabel(T("Form.Quality"), advanced_);
	quality_ = new QComboBox(advanced_);
	quality_->setObjectName(QStringLiteral("combo"));
	quality_->setFocusPolicy(Qt::StrongFocus);
	qualityLabel->setBuddy(quality_);
	describe(quality_, T("Form.Quality"), T("Form.Quality.Tip"));
	qualityBox->addWidget(qualityLabel);
	qualityBox->addWidget(quality_);
	advancedLayout_->addLayout(qualityBox);
	qualityNote_ = makeLabel(T("Form.Quality.SameNote"), "fieldHint", advanced_, true);
	advancedLayout_->addWidget(qualityNote_);

	// Settings only: the rest of what an output can be set to.
	more_ = new QWidget(advanced_);
	auto *moreGrid = new QGridLayout(more_);
	moreGrid->setContentsMargins(0, 0, 0, 0);
	moreGrid->setHorizontalSpacing(12);
	moreGrid->setVerticalSpacing(7);
	encoder_ = new QComboBox(more_);
	audioTrack_ = new QComboBox(more_);
	delay_ = new QSpinBox(more_);
	canvas_ = new QComboBox(more_);
	for (QWidget *w : {static_cast<QWidget *>(encoder_), static_cast<QWidget *>(audioTrack_),
			   static_cast<QWidget *>(delay_), static_cast<QWidget *>(canvas_)}) {
		w->setObjectName(QStringLiteral("combo"));
		w->setFocusPolicy(Qt::StrongFocus);
	}
	for (int t = 1; t <= 6; ++t)
		audioTrack_->addItem(T("Form.AudioTrack.Item").arg(t), t);
	delay_->setRange(0, 3600);
	delay_->setSuffix(QStringLiteral(" s"));
	delay_->setSpecialValueText(T("Form.Delay.None"));
	describe(encoder_, T("Form.Encoder"), T("Form.Encoder.Tip"));
	describe(audioTrack_, T("Form.AudioTrack"), T("Form.AudioTrack.Tip"));
	describe(delay_, T("Form.Delay"), T("Form.Delay.Tip"));
	describe(canvas_, T("Form.Canvas"), T("Form.Canvas.Tip"));
	auto addMore = [&](int r, int c, const QString &label, QWidget *w) {
		auto *l = smallLabel(label, more_);
		l->setBuddy(w);
		moreGrid->addWidget(l, r * 2, c);
		moreGrid->addWidget(w, r * 2 + 1, c);
		return l;
	};
	addMore(0, 0, T("Form.Encoder"), encoder_);
	addMore(0, 1, T("Form.AudioTrack"), audioTrack_);
	addMore(1, 0, T("Form.Delay"), delay_);
	canvasLabel_ = addMore(1, 1, T("Form.Canvas"), canvas_);
	advancedLayout_->addWidget(more_);
	more_->setVisible(mode_ == Mode::Edit);
	advanced_->hide();
	layout->addWidget(advanced_);
	connect(advancedToggle_, &Disclosure::toggled, this, [this](bool open) {
		advanced_->setVisible(open);
		advancedToggle_->setSummary(open ? QString() : T("Form.Advanced.Summary"));
	});
	connect(quality_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
		[this] { qualityNote_->setVisible(mode_ == Mode::Edit && quality_->currentIndex() == 0); });

	for (Field *f : {name_, server_, key_}) {
		connect(f->edit(), &QLineEdit::textChanged, this, &PlatformForm::checkLive);
		connect(f->edit(), &QLineEdit::returnPressed, this, &PlatformForm::submitted);
	}
}

void PlatformForm::applyTheme(const ThemeColors &c)
{
	colors_ = c;
	advancedToggle_->setColors(c.text2, c.text3, c.focus);
	for (QPushButton *b : {pasteServer_, pasteKey_})
		b->setIcon(lineIconSet(QStringLiteral("paste"), c.text));
	help_->setIcon(lineIconSet(QStringLiteral("ext"), c.emberText));
	logo_->setPixmap(platformTile(original_.platform, 40, devicePixelRatioF()));
}

void PlatformForm::setDestination(const Destination &d, bool isNew, const QString &note)
{
	original_ = d;
	isNew_ = isNew;
	const PlatformInfo &info = platformInfo(d.platform);
	const QString name = platformName(d.platform);
	logo_->setPixmap(platformTile(d.platform, 40, devicePixelRatioF()));
	logo_->setAccessibleName(name);
	title_->setText(d.platform == Platform::Custom && !d.name.trimmed().isEmpty() ? d.name.trimmed() : name);
	note_->setText(note);
	note_->setVisible(!note.isEmpty());

	const bool custom = d.platform == Platform::Custom;
	const bool kick = d.platform == Platform::Kick;
	name_->setVisible(custom);
	name_->edit()->setText(d.name);
	name_->edit()->setPlaceholderText(T("Form.Name.Placeholder"));
	// Kick shows its server and key together, and a custom server has no
	// default: there the server sits next to the key. Twitch and YouTube
	// have theirs filled in, tucked under Advanced.
	const bool serverOnTop = custom || kick;
	server_->setParent(serverOnTop ? serverSlotTop_ : serverSlotAdvanced_);
	(serverOnTop ? serverSlotTop_ : serverSlotAdvanced_)->layout()->addWidget(server_);
	server_->show();
	serverSlotTop_->setVisible(serverOnTop);
	serverSlotAdvanced_->setVisible(!serverOnTop);
	pasteServer_->setVisible(serverOnTop);
	server_->setLabel(kick ? T("Form.StreamUrl") : T("Form.Server"));
	server_->edit()->setText(d.server);
	server_->edit()->setPlaceholderText(custom ? QStringLiteral("rtmps://") : QString());
	if (d.platform == Platform::YouTube)
		server_->setHint(T("Form.Server.YouTube"));
	else if (d.platform == Platform::Twitch)
		server_->setHint(T("Form.Server.Twitch"));
	else
		server_->setHint(QString());

	const bool stored = !isNew && Config::instance().hasKey(d.id);
	key_->edit()->clear();
	key_->setStoredMode(stored && mode_ == Mode::Edit);
	replaceKey_->setVisible(stored && mode_ == Mode::Edit);
	pasteKey_->setVisible(!(stored && mode_ == Mode::Edit));
	key_->edit()->setPlaceholderText(stored ? T("Form.Key.KeepStored") : QString());
	key_->setHint(stored && mode_ == Mode::Edit ? T("Form.Key.StoredHint") : QString());
	key_->setError(QString(), colors_);
	server_->setError(QString(), colors_);

	help_->setVisible(info.keyHelpUrl[0] != '\0');
	help_->setText(kick ? T("Form.WhereKick") : T("Form.WhereKey").arg(name));
	describe(help_, help_->text(), T("Form.WhereKey.Tip"));

	advancedToggle_->setVisible(!custom || mode_ == Mode::Edit);
	advancedToggle_->setChecked(mode_ == Mode::Edit);
	advanced_->setVisible(mode_ == Mode::Edit);
	advancedToggle_->setSummary(mode_ == Mode::Edit ? QString() : T("Form.Advanced.Summary"));
	fillQualities();
	if (mode_ == Mode::Edit) {
		fillEncoders();
		fillCanvases();
		audioTrack_->setCurrentIndex(qMax(0, audioTrack_->findData(d.audioTrack)));
		delay_->setValue(d.delaySeconds);
	}
	setCanContinue(true);
}

void PlatformForm::fillQualities()
{
	const QSignalBlocker block(quality_);
	quality_->clear();
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const PlatformInfo &info = platformInfo(original_.platform);
	const int fps = qMin(main.configured.fps > 0 ? main.configured.fps : 60, info.maxFps);
	const int base = main.configured.height > 0 ? main.configured.height : 1080;
	// 0: the same as OBS's stream (shares OBS's encoder when it can)
	quality_->addItem(T("Form.Quality.Same"), QVariant::fromValue(QPoint(0, 0)));
	for (const int h : {1080, 720, 480}) {
		if (h > base || h > info.maxHeight)
			continue;
		const int kbps = recommendedBitrateKbps(original_.platform, h, fps);
		quality_->addItem(T("Form.Quality.Item").arg(h).arg(fps).arg(QString::number(kbps / 1000.0, 'g', 2)),
				  QVariant::fromValue(QPoint(h, kbps)));
	}
	int pick = 0;
	if (isNew_) {
		// A platform that would look better than OBS's stream, or can't take
		// OBS's settings, starts from its own best fit (Twitch: 1080p60, 6 Mbit/s).
		VideoSettings wanted = main.configured;
		if (!settingsCanShare(original_.platform, wanted, main.configured) ||
		    main.configured.bitrateKbps > info.maxBitrateKbps) {
			for (int i = 1; i < quality_->count(); ++i) {
				const QPoint v = quality_->itemData(i).toPoint();
				if (v.y() <= info.maxBitrateKbps) {
					pick = i;
					break;
				}
			}
		}
	} else if (original_.encoderMode == EncoderMode::Auto && original_.height == base &&
		   original_.bitrateKbps == main.configured.bitrateKbps) {
		pick = 0;
	} else {
		pick = -1;
		for (int i = 1; i < quality_->count(); ++i) {
			const QPoint v = quality_->itemData(i).toPoint();
			if (v.x() == original_.height && v.y() == original_.bitrateKbps)
				pick = i;
		}
		if (pick < 0) {
			// Set by hand earlier: kept as it is.
			quality_->addItem(T("Form.Quality.Own")
						  .arg(original_.height)
						  .arg(fps)
						  .arg(QString::number(original_.bitrateKbps / 1000.0, 'g', 3)),
					  QVariant::fromValue(QPoint(original_.height, original_.bitrateKbps)));
			pick = quality_->count() - 1;
		}
	}
	quality_->setCurrentIndex(pick);
	qualityNote_->setVisible(mode_ == Mode::Edit && pick == 0);
}

void PlatformForm::fillEncoders()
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

void PlatformForm::fillCanvases()
{
	canvas_->clear();
	canvas_->addItem(T("Form.Canvas.Main"), QString());
	for (const CanvasInfo &c : listOtherCanvases())
		canvas_->addItem(QStringLiteral("%1 (%2×%3)").arg(c.name).arg(c.width).arg(c.height), c.uuid);
	if (!original_.canvasUuid.isEmpty() && canvas_->findData(original_.canvasUuid) < 0)
		canvas_->addItem(T("Error.CanvasMissing"), original_.canvasUuid);
	canvas_->setCurrentIndex(qMax(0, canvas_->findData(original_.canvasUuid)));
	// Only shown when there is a choice (BluFox's vertical picture, or another plugin's canvas).
	canvas_->setVisible(canvas_->count() > 1);
	canvasLabel_->setVisible(canvas_->count() > 1);
}

void PlatformForm::setCanContinue(bool ok)
{
	if (ok == canContinue_)
		return;
	canContinue_ = ok;
	emit canContinueChanged(ok);
}

void PlatformForm::checkLive()
{
	// Clear problems as soon as the text changes; show a pasted server in the
	// key field right away, because that's the common slip.
	const QString name = platformName(original_.platform);
	QString keyProblem;
	const std::string typed = key_->edit()->text().trimmed().toStdString();
	if (!typed.empty()) {
		switch (checkStreamKey(original_.platform, typed)) {
		case KeyCheck::LooksLikeUrl:
			keyProblem = T("Form.Error.KeyIsServer").arg(name);
			break;
		case KeyCheck::HasWhitespace:
			keyProblem = T("Form.Error.KeySpaces");
			break;
		case KeyCheck::TooLong:
			keyProblem = T("Form.Error.KeyTooLong");
			break;
		default:
			break;
		}
	}
	key_->setError(keyProblem, colors_);
	server_->setError(QString(), colors_);
	setCanContinue(keyProblem.isEmpty());
}

bool PlatformForm::validate()
{
	const PlatformInfo &info = platformInfo(original_.platform);
	const QString name = platformName(original_.platform);
	QString serverProblem;
	switch (validateIngestUrl(server_->edit()->text().toStdString(), info.requiresSecure)) {
	case IngestUrlStatus::Ok:
	case IngestUrlStatus::OkInsecure:
		break;
	case IngestUrlStatus::Empty:
		serverProblem = T("Form.Error.ServerEmpty");
		break;
	case IngestUrlStatus::LooksLikeKey:
		serverProblem = T("Form.Error.ServerIsKey");
		break;
	case IngestUrlStatus::NeedsSecure:
		serverProblem = T("Form.Error.NeedsRtmps").arg(name);
		break;
	case IngestUrlStatus::BadScheme:
	case IngestUrlStatus::Malformed:
		serverProblem = T("Form.Error.ServerInvalid");
		break;
	}
	QString keyProblem;
	const std::string typed = key_->edit()->text().trimmed().toStdString();
	const bool haveStored = !isNew_ && Config::instance().hasKey(original_.id);
	if (typed.empty() && !haveStored)
		keyProblem = T("Form.Error.KeyEmpty");
	if (!typed.empty()) {
		switch (checkStreamKey(original_.platform, typed)) {
		case KeyCheck::LooksLikeUrl:
			keyProblem = T("Form.Error.KeyIsServer").arg(name);
			break;
		case KeyCheck::HasWhitespace:
			keyProblem = T("Form.Error.KeySpaces");
			break;
		case KeyCheck::TooLong:
			keyProblem = T("Form.Error.KeyTooLong");
			break;
		case KeyCheck::UnexpectedShape:
			// The user may know better (formats change): a note, not a stop.
			key_->setHint(T("Form.Warn.KeyShape").arg(name));
			break;
		default:
			break;
		}
	}
	if (serverProblem.isEmpty()) {
		const std::string server = server_->edit()->text().trimmed().toStdString();
		if (checkServerHost(original_.platform, server) == ServerHostCheck::UnexpectedHost)
			server_->setHint(T("Form.Warn.ServerHost").arg(name));
		else if (warnInsecureServer(original_.platform, server))
			server_->setHint(T("Form.Warn.Insecure"));
	}
	server_->setError(serverProblem, colors_);
	key_->setError(keyProblem, colors_);
	if (!serverProblem.isEmpty() && !serverSlotTop_->isVisible()) {
		advancedToggle_->setChecked(true);
		advanced_->show();
	}
	if (!serverProblem.isEmpty())
		server_->edit()->setFocus();
	else if (!keyProblem.isEmpty())
		key_->edit()->setFocus();
	setCanContinue(keyProblem.isEmpty() && serverProblem.isEmpty());
	return keyProblem.isEmpty() && serverProblem.isEmpty();
}

Destination PlatformForm::destination() const
{
	Destination d = original_;
	d.name = name_->edit()->text().trimmed().left(40);
	d.server = server_->edit()->text().trimmed();
	const QPoint q = quality_->currentData().toPoint();
	const MainStreamInfo main = OutputManager::instance().mainStream();
	if (q.x() == 0) {
		// Same as OBS's stream: shares OBS's encoder when the platform takes it.
		d.encoderMode = EncoderMode::Auto;
		d.height = main.configured.height > 0 ? main.configured.height : d.height;
		d.bitrateKbps = qMin(main.configured.bitrateKbps > 0 ? main.configured.bitrateKbps : d.bitrateKbps,
				     platformInfo(d.platform).maxBitrateKbps);
	} else {
		d.encoderMode = EncoderMode::Auto;
		d.height = q.x();
		d.bitrateKbps = q.y();
	}
	if (mode_ == Mode::Edit) {
		if (encoder_->currentData().isValid())
			d.encoderId = encoder_->currentData().toString();
		d.audioTrack = audioTrack_->currentData().toInt();
		d.delaySeconds = delay_->value();
		d.canvasUuid = canvas_->currentData().toString();
		if (!d.canvasUuid.isEmpty())
			d.encoderMode = EncoderMode::Own;
	}
	return d;
}

std::string PlatformForm::takeKey()
{
	std::string key = key_->edit()->text().trimmed().toStdString();
	key_->edit()->clear();
	return key;
}

void PlatformForm::focusFirstField()
{
	if (name_->isVisible() && name_->edit()->text().isEmpty())
		name_->edit()->setFocus();
	else if (serverSlotTop_->isVisible() && server_->edit()->text().isEmpty())
		server_->edit()->setFocus();
	else if (!key_->storedMode())
		key_->edit()->setFocus();
	else
		replaceKey_->setFocus();
}

} // namespace blufox
