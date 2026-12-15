// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock.hpp"
#include "i18n.hpp"
#include "settings_dialog.hpp"

#include "../core/avatar.hpp"
#include "../core/quality.hpp"
#include "../multistream/output_manager.hpp"
#include "../net/blufox_api.hpp"
#include "../net/update_check.hpp"
#include "../secrets/credential_store.hpp"

#include <obs-frontend-api.h>
#include <obs.h>

#include <QDateTime>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QTimer>

#include <cstring>

namespace blufox {

// ---------------------------------------------------------------------------
// One platform: icon, name, details, dot + state label, Start/Stop.

class PlatformRow : public QWidget {
public:
	PlatformRow(QWidget *parent) : QWidget(parent)
	{
		auto *row = new QHBoxLayout(this);
		row->setContentsMargins(0, 2, 0, 2);
		icon_ = new QLabel(this);
		auto *text = new QVBoxLayout();
		text->setSpacing(0);
		name_ = new QLabel(this);
		QFont f = name_->font();
		f.setBold(true);
		name_->setFont(f);
		name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		name_->setMinimumWidth(40);
		detail_ = new QLabel(this);
		detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		advice_ = new QLabel(this);
		advice_->setWordWrap(true);
		advice_->setTextFormat(Qt::PlainText);
		advice_->hide();
		text->addWidget(name_);
		text->addWidget(detail_);
		text->addWidget(advice_);
		dot_ = new StatusDot(this);
		state_ = new QLabel(this);
		toggle_ = new QPushButton(this);
		toggle_->setFocusPolicy(Qt::StrongFocus);
		row->addWidget(icon_);
		row->addLayout(text, 1);
		row->addWidget(dot_);
		row->addWidget(state_);
		row->addWidget(toggle_);
		QObject::connect(toggle_, &QPushButton::clicked, this, [this] {
			if (id_.isEmpty()) {
				// The main row's button: OBS's own stream is set in OBS.
				openObsSettings();
				return;
			}
			OutputManager &om = OutputManager::instance();
			if (running_) {
				om.stop(id_);
				return;
			}
			// Set to always share OBS's main encoder, but OBS's own stream
			// isn't set up: ask instead of starting something else.
			if (need_ == MainStreamNeed::SharesEncoder && !offerOwnEncoder(id_, window()))
				return;
			om.start(id_);
		});
	}

	void update(const OutputStatus &s, const ThemeColors &c)
	{
		id_ = s.id;
		need_ = s.mainNeed;
		icon_->setPixmap(platformIcon(s.platform).pixmap(22, 22));
		name_->setText(s.isMain ? T("Dock.MainName").arg(s.name) : s.name);

		QStringList parts;
		if (s.video.bitrateKbps > 0)
			parts << QStringLiteral("%1 kbps").arg(s.video.bitrateKbps);
		if (s.video.height > 0)
			parts << QStringLiteral("%1p%2").arg(s.video.height).arg(s.video.fps);
		if (!s.isMain)
			parts << (s.sharesMainEncoder ? T("Dock.SharedEncoder") : T("Dock.OwnEncoder"));
		if (!s.canvasName.isEmpty())
			parts << s.canvasName;
		if (s.state == OutputState::Live || s.state == OutputState::Reconnecting)
			parts << T("Dock.Dropped").arg(s.droppedFrames);
		if (s.state == OutputState::Error && !s.lastError.isEmpty())
			parts = QStringList{s.lastError};
		if (!s.enabled)
			parts = QStringList{T("Dock.Disabled")};
		if (s.notSetUp)
			parts = QStringList{T("Main.NotSetUp"), T("Main.SetIn")};
		detail_->setText(parts.join(QStringLiteral(" · ")));
		detail_->setToolTip(detail_->text());

		dot_->setColor(stateColor(c, s.state));
		state_->setText(stateText(s.state));
		if (mutedColor_ != c.muted) {
			mutedColor_ = c.muted;
			makeMuted(detail_, c);
		}

		// Dropped frames in plain language: where they get lost and what helps.
		QString advice;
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
			// Rendering is shared by all outputs: say it once, on the main row.
			if (s.isMain || !OutputManager::instance().mainStream().active)
				advice = T("Drops.Render").arg(pct);
			break;
		case DropCause::None:
			break;
		}
		const QString need = mainNeedText(s.mainNeed);
		if (!need.isEmpty() && s.enabled)
			advice = advice.isEmpty() ? need : need + QStringLiteral("\n") + advice;
		advice_->setText(advice);
		advice_->setVisible(!advice.isEmpty());

		const QString summary =
			QStringLiteral("%1: %2. %3 %4").arg(name_->text(), state_->text(), detail_->text(), advice);
		setAccessibleName(summary);
		state_->setAccessibleName(summary);

		if (s.isMain) {
			toggle_->setVisible(s.notSetUp);
			toggle_->setText(T("Main.OpenSettings"));
			describe(toggle_, T("Main.OpenSettings"), T("Main.OpenSettings.Tip"));
			running_ = false;
			return;
		}
		toggle_->setVisible(s.enabled);
		running_ = s.state != OutputState::Off && s.state != OutputState::Error;
		toggle_->setText(running_ ? T("Dock.Stop") : T("Dock.Start"));
		describe(toggle_, (running_ ? T("Dock.Stop.Name") : T("Dock.Start.Name")).arg(s.name));
	}

private:
	QString id_;
	MainStreamNeed need_ = MainStreamNeed::None;
	bool running_ = false;
	QColor mutedColor_;
	QLabel *icon_;
	QLabel *name_;
	QLabel *detail_;
	QLabel *advice_;
	StatusDot *dot_;
	QLabel *state_;
	QPushButton *toggle_;
};

// ---------------------------------------------------------------------------

BluFoxDock::BluFoxDock(QWidget *parent) : QWidget(parent)
{
	setObjectName(QStringLiteral("blufoxLiveDock"));
	setAccessibleName(T("Dock.Title"));
	// Everything sits in a scroll area, so a small dock scrolls instead of
	// squashing rows on top of each other.
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll);
	scroll->setWidget(content);
	outer->addWidget(scroll);
	auto *layout = new QVBoxLayout(content);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	// Header: logo, "Live on 3 platforms", live time
	auto *header = new QHBoxLayout();
	logo_ = new QLabel(this);
	logo_->setPixmap(logoIcon().pixmap(20, 20));
	logo_->setAccessibleName(QStringLiteral("BluFox Live"));
	headline_ = new QLabel(this);
	QFont hf = headline_->font();
	hf.setBold(true);
	headline_->setFont(hf);
	liveTime_ = new QLabel(this);
	QFont tf = liveTime_->font();
	tf.setPointSizeF(tf.pointSizeF() * 1.3);
	tf.setBold(true);
	tf.setStyleHint(QFont::Monospace);
	liveTime_->setFont(tf);
	liveTime_->setAccessibleName(T("Dock.LiveTime"));
	header->addWidget(logo_);
	header->addWidget(headline_, 1);
	header->addWidget(liveTime_);
	layout->addLayout(header);

	rowsLayout_ = new QVBoxLayout();
	rowsLayout_->setSpacing(2);
	layout->addLayout(rowsLayout_);

	upload_ = new QLabel(this);
	upload_->setWordWrap(true);
	layout->addWidget(upload_);

	banner_ = new Banner(this);
	layout->addWidget(banner_);

	// The channel: its profile picture (or the first letter of its name)
	channel_ = new QWidget(this);
	auto *channelRow = new QHBoxLayout(channel_);
	channelRow->setContentsMargins(0, 4, 0, 0);
	avatar_ = new QLabel(channel_);
	avatar_->setFixedSize(28, 28);
	channelName_ = new QLabel(channel_);
	channelName_->setTextFormat(Qt::PlainText);
	QFont cf = channelName_->font();
	cf.setBold(true);
	channelName_->setFont(cf);
	channelRow->addWidget(avatar_);
	channelRow->addWidget(channelName_, 1);
	channel_->hide();
	layout->addWidget(channel_);

	// BluFox numbers
	stats_ = new QWidget(this);
	auto *grid = new QGridLayout(stats_);
	grid->setContentsMargins(0, 4, 0, 4);
	const char *captions[] = {"Dock.Viewers", "Dock.ChatPerMin", "Dock.NextAd", "Dock.Moments"};
	QLabel **values[] = {&viewers_, &chat_, &nextAd_, &moments_};
	for (int i = 0; i < 4; ++i) {
		statsCaption_[i] = new QLabel(T(captions[i]), stats_);
		*values[i] = new QLabel(QStringLiteral("–"), stats_);
		QFont vf = (*values[i])->font();
		vf.setPointSizeF(vf.pointSizeF() * 1.2);
		vf.setBold(true);
		(*values[i])->setFont(vf);
		grid->addWidget(statsCaption_[i], 0, i);
		grid->addWidget(*values[i], 1, i);
	}
	layout->addWidget(stats_);

	raid_ = new QLabel(this);
	raid_->setWordWrap(true);
	raid_->setTextFormat(Qt::PlainText);
	raid_->hide();
	layout->addWidget(raid_);

	// Big Clip and Marker buttons
	auto *actions = new QHBoxLayout();
	clip_ = new QPushButton(T("Dock.Clip"), this);
	marker_ = new QPushButton(T("Dock.Marker"), this);
	for (QPushButton *b : {clip_, marker_}) {
		b->setMinimumHeight(40);
		b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		QFont bf = b->font();
		bf.setPointSizeF(bf.pointSizeF() * 1.15);
		bf.setBold(true);
		b->setFont(bf);
		actions->addWidget(b);
	}
	describe(clip_, T("Dock.Clip"), T("Dock.Clip.Tip"));
	describe(marker_, T("Dock.Marker"), T("Dock.Marker.Tip"));
	layout->addLayout(actions);

	feedback_ = new QLabel(this);
	feedback_->setAccessibleName(T("Dock.Feedback"));
	feedback_->hide();
	layout->addWidget(feedback_);

	openBluFox_ = new QPushButton(T("Dock.OpenBluFox"), this);
	title_ = new QPushButton(T("Dock.SetTitle"), this);
	platforms_ = new QPushButton(T("Dock.Platforms"), this);
	account_ = new QPushButton(this);
	describe(openBluFox_, T("Dock.OpenBluFox"), T("Dock.OpenBluFox.Tip"));
	describe(title_, T("Dock.SetTitle"), T("Dock.SetTitle.Tip"));
	describe(platforms_, T("Dock.Platforms"), T("Dock.Platforms.Tip"));
	// Two columns, so a narrow dock never cuts buttons off.
	auto *bottom = new QGridLayout();
	bottom->addWidget(platforms_, 0, 0);
	bottom->addWidget(title_, 0, 1);
	bottom->addWidget(openBluFox_, 1, 0);
	bottom->addWidget(account_, 1, 1);
	for (QPushButton *b : {platforms_, title_, openBluFox_, account_})
		b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	layout->addLayout(bottom);

	// The read-only chat (Twitch + YouTube from BluFox). It stays in this
	// dock: it is never an OBS source and never goes into a scene or an
	// output, because Twitch's Terms of Service forbid merged chat on the
	// Twitch stream.
	chatSection_ = new QWidget(this);
	auto *chatLayout = new QVBoxLayout(chatSection_);
	chatLayout->setContentsMargins(0, 6, 0, 0);
	auto *chatHeader = new QHBoxLayout();
	auto *chatTitle = new QLabel(T("Chat.Title"), chatSection_);
	QFont chf = chatTitle->font();
	chf.setBold(true);
	chatTitle->setFont(chf);
	chatToggle_ = new QPushButton(chatSection_);
	chatToggle_->setCheckable(true);
	chatToggle_->setChecked(Config::instance().dockChatOpen);
	chatHeader->addWidget(chatTitle, 1);
	chatHeader->addWidget(chatToggle_);
	chatLayout->addLayout(chatHeader);
	chatView_ = new ChatView(chatSection_);
	chatLayout->addWidget(chatView_);
	chatSection_->hide();
	layout->addWidget(chatSection_);
	layout->addStretch(1);
	connect(chatToggle_, &QPushButton::toggled, this, [this](bool open) {
		Config::instance().dockChatOpen = open;
		Config::instance().save();
		updateChatPolling();
	});

	connect(clip_, &QPushButton::clicked, this, [] { BluFoxApi::instance().createClip(); });
	connect(marker_, &QPushButton::clicked, this, [] { BluFoxApi::instance().addMarker(); });
	connect(openBluFox_, &QPushButton::clicked, this, [] { openHttpsLink(BluFoxApi::dashboardUrl()); });
	connect(title_, &QPushButton::clicked, this, &BluFoxDock::setTitle);
	connect(platforms_, &QPushButton::clicked, this, &BluFoxDock::openSettings);
	connect(account_, &QPushButton::clicked, this, [this] {
		if (BluFoxApi::instance().isSignedIn())
			openSettings();
		else
			signIn();
	});

	OutputManager &om = OutputManager::instance();
	connect(&om, &OutputManager::changed, this, &BluFoxDock::refresh);

	BluFoxApi &api = BluFoxApi::instance();
	connect(&api, &BluFoxApi::summaryUpdated, this, &BluFoxDock::refreshSummary);
	connect(&api, &BluFoxApi::avatarUpdated, this, &BluFoxDock::refreshAvatar);
	connect(&api, &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		if (signedIn)
			tokenRejected_ = false;
		refreshSummary();
		refresh();
		updateChatPolling();
	});
	connect(&api, &BluFoxApi::tokenRejected, this, [this] {
		tokenRejected_ = true;
		refresh();
	});
	connect(&api, &BluFoxApi::actionFinished, this,
		[this](const QString &, bool, const QString &textKey) { flash(T(textKey)); });
	connect(&api, &BluFoxApi::deviceLoginFinished, this, [this](bool ok, const QString &) {
		if (ok)
			refresh();
	});

	connect(&UpdateCheck::instance(), &UpdateCheck::updateAvailable, this,
		[this](const QString &tag, const QString &url) {
			updateTag_ = tag;
			updateUrl_ = url;
			refresh();
		});

	applyTheme();
	refreshSummary();
	refresh();
	updateChatPolling();
}

void BluFoxDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	dockVisible_ = true;
	updateChatPolling();
}

void BluFoxDock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	dockVisible_ = false;
	updateChatPolling();
}

void BluFoxDock::updateChatPolling()
{
	const bool signedIn = BluFoxApi::instance().isSignedIn();
	const bool open = chatToggle_->isChecked();
	chatSection_->setVisible(signedIn);
	chatView_->setVisible(open);
	chatToggle_->setText(open ? T("Chat.Hide") : T("Chat.Show"));
	describe(chatToggle_, chatToggle_->text(), open ? T("Chat.Hide.Tip") : T("Chat.Show.Tip"));
	// Asks BluFox for chat only while someone can see it.
	BluFoxApi::instance().setChatActive(signedIn && open && dockVisible_);
}

void BluFoxDock::refreshAvatar()
{
	const BluFoxApi &api = BluFoxApi::instance();
	const QString name = api.summary().displayName;
	const qreal ratio = devicePixelRatioF();
	const int side = 28;
	QPixmap pixmap(QSize(side, side) * ratio);
	pixmap.setDevicePixelRatio(ratio);
	pixmap.fill(Qt::transparent);
	QPainter p(&pixmap);
	p.setRenderHint(QPainter::Antialiasing);
	QPainterPath circle;
	circle.addEllipse(QRectF(0, 0, side, side));
	const QImage &image = api.avatar();
	if (!image.isNull()) {
		p.setClipPath(circle);
		p.drawImage(QRectF(0, 0, side, side), image);
		avatar_->setAccessibleName(T("Dock.ProfilePicture").arg(name));
	} else {
		// No picture from Twitch (or not loaded): the first letter of the name.
		p.fillPath(circle, colors_.border);
		p.setPen(colors_.text);
		QFont f = font();
		f.setBold(true);
		f.setPixelSize(side / 2);
		p.setFont(f);
		p.drawText(QRectF(0, 0, side, side), Qt::AlignCenter,
			   QString::fromStdString(avatarInitial(name.toStdString())));
		avatar_->setAccessibleName(name);
	}
	p.end();
	avatar_->setPixmap(pixmap);
}

void BluFoxDock::changeEvent(QEvent *event)
{
	if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
		// Re-reading the palette inside this event would loop through our
		// own style sheet changes, so do it on the next turn.
		QTimer::singleShot(0, this, &BluFoxDock::applyTheme);
	}
	QWidget::changeEvent(event);
}

void BluFoxDock::applyTheme()
{
	const ThemeColors c = themeColors(palette());
	if (colors_.ember.isValid() && c.background == colors_.background && c.text == colors_.text)
		return;
	colors_ = c;
	accountStyled_ = -1;
	makeMuted(upload_, c);
	makeMuted(feedback_, c);
	for (QLabel *l : statsCaption_)
		makeMuted(l, c);
	banner_->applyTheme(c);
	chatView_->applyTheme(c);
	refreshAvatar();
	refresh();
}

void BluFoxDock::refresh()
{
	if (!colors_.ember.isValid())
		colors_ = themeColors(palette());
	OutputManager &om = OutputManager::instance();
	const QVector<OutputStatus> statuses = om.statuses();

	// Rows: keep one widget per output, in config order.
	std::map<QString, PlatformRow *> next;
	int liveCount = 0;
	for (const OutputStatus &s : statuses) {
		const QString key = s.isMain ? QStringLiteral("__main__") : s.id;
		PlatformRow *row = nullptr;
		auto it = rows_.find(key);
		if (it != rows_.end()) {
			row = it->second;
			rows_.erase(it);
		} else {
			row = new PlatformRow(this);
		}
		rowsLayout_->removeWidget(row);
		rowsLayout_->addWidget(row);
		row->update(s, colors_);
		next[key] = row;
		if (s.state == OutputState::Live || s.state == OutputState::Reconnecting)
			++liveCount;
	}
	for (auto &old : rows_)
		old.second->deleteLater();
	rows_ = std::move(next);

	// Headline and live time
	const qint64 since = om.liveSinceMs();
	if (liveCount > 0) {
		headline_->setText(liveCount == 1 ? T("Dock.LiveOnOne") : T("Dock.LiveOnMany").arg(liveCount));
		liveTime_->setText(QString::fromStdString(
			formatDuration(since > 0 ? (QDateTime::currentMSecsSinceEpoch() - since) / 1000 : 0)));
		liveTime_->show();
	} else {
		headline_->setText(T("Dock.NotLive"));
		liveTime_->hide();
	}
	liveTime_->setAccessibleDescription(liveTime_->text());

	// Upload: every platform is a full upload. While something is live, what
	// the running outputs use; before that, what all of them would need.
	std::vector<OutputLoad> loads;
	for (const OutputStatus &s : statuses) {
		if (!s.enabled || s.notSetUp)
			continue;
		OutputLoad l;
		l.name = s.name.toStdString();
		l.platform = s.platform;
		l.videoKbps = s.video.bitrateKbps;
		l.audioKbps = s.audioKbps;
		l.isMain = s.isMain;
		l.height = s.video.height;
		l.running = s.state == OutputState::Live || s.state == OutputState::Reconnecting;
		loads.push_back(l);
	}
	const UploadFigure upload = uploadFigure(loads);
	upload_->setText((upload.live ? T("Dock.Upload") : T("Dock.UploadPlanned"))
				 .arg(QString::number(upload.kbps / 1000.0, 'f', 1)));
	upload_->setVisible(!loads.empty());
	upload_->setAccessibleName(upload_->text());

	refreshBanner(statuses);

	const bool signedIn = BluFoxApi::instance().isSignedIn();
	const ChannelSummary &summary = BluFoxApi::instance().summary();
	// 'can' from the server says what this person may do right now.
	const bool canClip = summary.valid && summary.canClip;
	const bool canMarker = summary.valid && summary.canMarker;
	clip_->setVisible(!summary.valid || summary.canClip);
	marker_->setVisible(!summary.valid || summary.canMarker);
	clip_->setEnabled(signedIn && liveCount > 0 && canClip);
	marker_->setEnabled(signedIn && liveCount > 0 && canMarker);
	// A disabled button always says why, as tooltip and for screen readers.
	auto why = [&](const char *needsSignIn, const char *needsLive, const char *tip, bool can) {
		if (!signedIn)
			return T(needsSignIn);
		if (!summary.valid)
			return T("Dock.NeedsSummary");
		if (!can)
			return T("Dock.Error.NotAllowed");
		if (liveCount == 0)
			return T(needsLive);
		return T(tip);
	};
	const QString clipWhy = why("Dock.Clip.NeedsSignIn", "Dock.Clip.NeedsLive", "Dock.Clip.Tip", canClip);
	const QString markerWhy = why("Dock.Marker.NeedsSignIn", "Dock.Marker.NeedsLive", "Dock.Marker.Tip", canMarker);
	describe(clip_, T("Dock.Clip"), clipWhy);
	describe(marker_, T("Dock.Marker"), markerWhy);
	clip_->setAccessibleDescription(clipWhy);
	marker_->setAccessibleDescription(markerWhy);
	title_->setEnabled(signedIn && summary.valid && summary.canTitle);
	account_->setText(signedIn ? T("Dock.Account.Connected") : T("Dock.Account.Connect"));
	describe(account_, account_->text(),
		 signedIn ? T("Dock.Account.Connected.Tip") : T("Dock.Account.Connect.Tip"));
	if (accountStyled_ != (signedIn ? 1 : 0)) {
		accountStyled_ = signedIn ? 1 : 0;
		if (!signedIn) {
			makePrimary(account_, colors_);
		} else {
			account_->setObjectName(QString());
			account_->setStyleSheet(QString());
		}
	}
}

void BluFoxDock::refreshBanner(const QVector<OutputStatus> &statuses)
{
	std::vector<Issue> issues;
	const Config &cfg = Config::instance();

	std::vector<OutputLoad> loads;
	std::vector<NamedQuality> qualities;
	std::vector<QString> loadIds;
	int activeCount = 0;
	for (const OutputStatus &s : statuses) {
		if (s.state == OutputState::Error && !s.id.isEmpty())
			issues.push_back({IssueKind::OutputError, s.id.toStdString()});
		if (s.keepsReconnecting)
			issues.push_back({IssueKind::KeepsReconnecting, s.id.toStdString()});
		// OBS's own stream counts only when OBS could start it.
		if (!s.enabled || s.notSetUp)
			continue;
		const bool running = s.state == OutputState::Live || s.state == OutputState::Reconnecting;
		if (running)
			++activeCount;
		if (running && s.congestion > 0.6f)
			issues.push_back({IssueKind::UploadTooLow, std::string()});
		OutputLoad l;
		l.name = s.name.toStdString();
		l.platform = s.platform;
		l.videoKbps = s.video.bitrateKbps;
		l.audioKbps = s.audioKbps;
		l.isMain = s.isMain;
		l.height = s.video.height;
		loads.push_back(l);
		loadIds.push_back(s.id);
		qualities.push_back({s.id.toStdString(), s.platform, s.video});
	}
	const UploadAssessment upload = assessUpload(loads, cfg.uploadKbps);
	if (upload.verdict == UploadVerdict::TooLow)
		issues.push_back({IssueKind::UploadTooLow, std::string()});
	for (const std::string &id : twitchFirstViolations(qualities))
		issues.push_back({IssueKind::TwitchNotBest, id});

	if (tokenRejected_ && !BluFoxApi::instance().isSignedIn())
		issues.push_back({IssueKind::BluFoxSignedOut, std::string()});
	if (!updateTag_.isEmpty())
		issues.push_back({IssueKind::UpdateAvailable, std::string()});

	const std::optional<Issue> pick = pickBanner(issues);
	if (!pick) {
		banner_->hide();
		return;
	}
	const QString id = QString::fromStdString(pick->subject);
	// An empty id is OBS's own stream ("OBS stream").
	const QString name = OutputManager::instance().outputName(id);

	switch (pick->kind) {
	case IssueKind::OutputError:
		banner_->show(T("Banner.Error").arg(name), T("Banner.Error.Action"),
			      [this, id] { editDestination(id); });
		break;
	case IssueKind::KeepsReconnecting:
		banner_->show(T("Banner.Reconnecting").arg(name), T("Banner.Reconnecting.Action"),
			      [this, id] { editDestination(id); });
		break;
	case IssueKind::UploadTooLow: {
		const int n = qMax(activeCount, static_cast<int>(loads.size()));
		if (upload.suggestLowerIndex >= 0) {
			const QString lowerId = loadIds[static_cast<size_t>(upload.suggestLowerIndex)];
			const Destination *ld = Config::instance().find(lowerId);
			const QString lowerName = ld ? ld->displayName() : QString();
			const int h = upload.suggestHeight;
			const int kbps = upload.suggestBitrateKbps;
			banner_->show(T("Banner.UploadLow").arg(n), T("Banner.UploadLow.Action").arg(lowerName).arg(h),
				      [lowerId, h, kbps] {
					      Destination *dest = Config::instance().find(lowerId);
					      if (!dest)
						      return;
					      dest->height = h;
					      dest->bitrateKbps = kbps;
					      dest->encoderMode = EncoderMode::Own;
					      Config::instance().save();
					      // Restarts only that output; the others keep going.
					      OutputManager::instance().restart(lowerId);
				      });
		} else {
			banner_->show(T("Banner.UploadLow").arg(n), T("Banner.UploadLow.Settings"),
				      [this] { openSettings(); });
		}
		break;
	}
	case IssueKind::CombinedChatInScene:
		break; // not detectable yet: the API does not say which overlay is the combined chat
	case IssueKind::TwitchNotBest: {
		const int t = bestTwitchIndex(qualities);
		if (t < 0) {
			banner_->hide();
			return;
		}
		const VideoSettings twitch = qualities[static_cast<size_t>(t)].video;
		if (id.isEmpty()) {
			// OBS's own stream is above Twitch. BluFox Live never rewrites
			// OBS's own output settings: explain and open OBS's Settings.
			banner_->show(T("Banner.TwitchNotBest").arg(name), T("Banner.TwitchNotBest.MainAction"),
				      [this, twitch] { explainMainAboveTwitch(twitch); });
			break;
		}
		banner_->show(T("Banner.TwitchNotBest").arg(name), T("Banner.TwitchNotBest.Action"),
			      [this, id, twitch] { matchTwitch(id, twitch); });
		break;
	}
	case IssueKind::BluFoxSignedOut:
		banner_->show(T("Banner.SignedOut"), T("Banner.SignedOut.Action"), [this] { signIn(); });
		break;
	case IssueKind::UpdateAvailable:
		banner_->show(T("Banner.Update").arg(updateTag_), T("Banner.Update.Action"),
			      [url = updateUrl_] { openHttpsLink(url); });
		break;
	}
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
	// A running output only picks up new settings when it starts again;
	// restart() does that for a live one and reloads an idle one.
	om.restart(id);
}

void BluFoxDock::explainMainAboveTwitch(const VideoSettings &twitch)
{
	const MainStreamInfo main = OutputManager::instance().mainStream();
	const VideoSettings &v = main.encoder.video;
	auto describeVideo = [](const VideoSettings &s) {
		return QStringLiteral("%1p%2, %3 kbps").arg(s.height).arg(s.fps).arg(s.bitrateKbps);
	};
	QMessageBox box(QMessageBox::Information, T("TwitchMain.Title"),
			T("TwitchMain.Text").arg(describeVideo(v), describeVideo(twitch)), QMessageBox::Cancel, this);
	QPushButton *open = box.addButton(T("Main.OpenSettings"), QMessageBox::AcceptRole);
	describe(open, T("Main.OpenSettings"), T("Main.OpenSettings.Tip"));
	box.setDefaultButton(open);
	box.exec();
	if (box.clickedButton() == open)
		openObsSettings();
	refresh();
}

void BluFoxDock::refreshSummary()
{
	BluFoxApi &api = BluFoxApi::instance();
	const bool signedIn = api.isSignedIn();
	stats_->setVisible(signedIn);
	const ChannelSummary &s = api.summary();
	channel_->setVisible(signedIn && s.valid && !s.displayName.isEmpty());
	channelName_->setText(s.displayName);
	refreshAvatar();
	const QString unknown = QStringLiteral("—");
	auto setValue = [](QLabel *label, const QString &caption, const QString &value) {
		label->setText(value);
		label->setAccessibleName(caption + QStringLiteral(": ") + value);
	};
	if (!signedIn || !s.valid) {
		for (QLabel *l : {viewers_, chat_, nextAd_, moments_})
			l->setText(unknown);
		raid_->hide();
		return;
	}
	// null from the server means "unknown", shown as a dash and never as 0.
	setValue(viewers_, T("Dock.Viewers"), s.viewers >= 0 ? QString::number(s.viewers) : unknown);
	setValue(chat_, T("Dock.ChatPerMin"), s.chatPerMinute >= 0 ? QString::number(s.chatPerMinute) : unknown);
	QString ad = unknown;
	if (s.nextAdAt.isValid()) {
		const qint64 secs = QDateTime::currentDateTimeUtc().secsTo(s.nextAdAt);
		ad = secs > 0 ? T("Dock.Minutes").arg((secs + 59) / 60) : T("Dock.AdNow");
	}
	setValue(nextAd_, T("Dock.NextAd"), ad);
	setValue(moments_, T("Dock.Moments"), s.momentsToday >= 0 ? QString::number(s.momentsToday) : unknown);

	if (s.lastRaid) {
		raid_->setText(s.lastRaid->from.isEmpty()
				       ? T("Dock.RaidAnonymous").arg(s.lastRaid->viewers)
				       : T("Dock.Raid").arg(s.lastRaid->from).arg(s.lastRaid->viewers));
		raid_->setAccessibleName(raid_->text());
		raid_->show();
	} else {
		raid_->hide();
	}
	refresh();
}

void BluFoxDock::openSettings()
{
	SettingsDialog dialog(this);
	dialog.exec();
	refresh();
}

void BluFoxDock::editDestination(const QString &id)
{
	Destination *d = Config::instance().find(id);
	if (!d) {
		openSettings();
		return;
	}
	DestinationDialog dialog(d, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	*d = dialog.destination();
	std::string key = dialog.takeKey();
	if (!key.empty())
		Config::instance().setKey(id, key, this, [this](bool stored) {
			if (!stored)
				flash(T("Settings.SessionOnly"));
		});
	secrets::wipe(key);
	Config::instance().save();
	OutputManager::instance().reloadConfig();
}

void BluFoxDock::signIn()
{
	QDialog dialog(this);
	dialog.setWindowTitle(T("SignIn.Title"));
	dialog.setWindowIcon(logoIcon());
	auto *layout = new QVBoxLayout(&dialog);
	auto *panel = new DeviceCodePanel(&dialog);
	panel->applyTheme(themeColors(dialog.palette()));
	layout->addWidget(panel);
	connect(panel, &DeviceCodePanel::finished, &dialog,
		[&dialog](bool ok) { ok ? dialog.accept() : dialog.reject(); });
	panel->begin();
	dialog.exec();
	BluFoxApi::instance().cancelDeviceLogin();
}

void BluFoxDock::setTitle()
{
	bool ok = false;
	const QString title = QInputDialog::getText(this, T("Dock.SetTitle"), T("Dock.SetTitle.Prompt"),
						    QLineEdit::Normal, QString(), &ok);
	if (ok && !title.trimmed().isEmpty())
		BluFoxApi::instance().setTitle(title.trimmed());
}

void BluFoxDock::flash(const QString &text)
{
	feedback_->setText(text);
	feedback_->setAccessibleDescription(text);
	feedback_->show();
	QTimer::singleShot(4000, feedback_, &QWidget::hide);
}

} // namespace blufox
