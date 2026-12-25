// SPDX-License-Identifier: GPL-2.0-or-later
#include "quick_runner.hpp"
#include "i18n.hpp"

#include "../core/status.hpp"
#include "../multistream/config.hpp"
#include "../net/blufox_api.hpp"
#include "../net/live_service.hpp"
#include "../scenes/obs_control.hpp"

#include <obs-module.h>
#include <obs.hpp>

#include <QMetaObject>

namespace blufox {

namespace {

constexpr const char *kHotkeyFile = "hotkeys.json";

QString hotkeyPath()
{
	char *path = obs_module_config_path(kHotkeyFile);
	const QString out = path ? QString::fromUtf8(path) : QString();
	bfree(path);
	return out;
}

} // namespace

QuickRunner &QuickRunner::instance()
{
	static QuickRunner *runner = new QuickRunner();
	return *runner;
}

QuickRunner::QuickRunner()
{
	layout_ = parseQuickActions(Config::instance().quickActions.toStdString());
	adTimer_.setSingleShot(true);
	connect(&adTimer_, &QTimer::timeout, this, [this] {
		// The ad is over: back to the scene before it.
		if (!sceneBeforeAd_.isEmpty() && layout_.ad.backAfter)
			obsctl::setProgramScene(sceneBeforeAd_);
		sceneBeforeAd_.clear();
		emit changed();
	});
	connect(&LiveService::instance(), &LiveService::queueChanged, this, [this] {
		const QueueView &q = LiveService::instance().queue();
		if (q.valid && q.brb != brbOn_) {
			brbOn_ = q.brb;
			emit changed();
		}
	});
	connect(&LiveService::instance(), &LiveService::brbChanged, this, [this](bool on) {
		brbOn_ = on;
		emit changed();
	});
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, &QuickRunner::changed);
}

void QuickRunner::setLayout(const QuickActionLayout &layout)
{
	layout_ = layout;
	Config &cfg = Config::instance();
	cfg.quickActions = QString::fromStdString(serializeQuickActions(layout));
	cfg.save();
	emit changed();
}

void QuickRunner::registerHotkeys()
{
	if (registered_)
		return;
	registered_ = true;
	OBSDataAutoRelease saved = obs_data_create_from_json_file_safe(hotkeyPath().toUtf8().constData(), "bak");
	for (const QuickActionInfo &info : quickActionCatalog()) {
		const QByteArray name = QByteArray("blufox_live.action.") + info.key;
		const QByteArray description = T("Hotkey.Prefix").arg(T(info.labelKey)).toUtf8();
		const obs_hotkey_id id = obs_hotkey_register_frontend(name.constData(), description.constData(),
								      &QuickRunner::hotkeyPressed, this);
		if (id == OBS_INVALID_HOTKEY_ID)
			continue;
		hotkeys_[id] = info.id;
		ids_[info.id] = id;
		if (saved) {
			OBSDataArrayAutoRelease bindings = obs_data_get_array(saved, name.constData());
			if (bindings)
				obs_hotkey_load(id, bindings);
		}
	}
	emit changed();
}

void QuickRunner::saveHotkeys()
{
	if (!registered_)
		return;
	OBSDataAutoRelease data = obs_data_create();
	for (const auto &entry : ids_) {
		const QByteArray name = QByteArray("blufox_live.action.") + quickActionInfo(entry.first).key;
		OBSDataArrayAutoRelease bindings = obs_hotkey_save(entry.second);
		obs_data_set_array(data, name.constData(), bindings);
	}
	const QString path = hotkeyPath();
	if (!path.isEmpty())
		obs_data_save_json_safe(data, path.toUtf8().constData(), "tmp", "bak");
}

void QuickRunner::shutdown()
{
	saveHotkeys();
	for (const auto &entry : hotkeys_)
		obs_hotkey_unregister(entry.first);
	hotkeys_.clear();
	ids_.clear();
	registered_ = false;
	adTimer_.stop();
}

void QuickRunner::hotkeyPressed(void *data, obs_hotkey_id id, obs_hotkey_t *, bool pressed)
{
	if (!pressed)
		return;
	auto *self = static_cast<QuickRunner *>(data);
	// OBS may call this from its hotkey thread: run on the UI thread.
	QMetaObject::invokeMethod(
		self,
		[self, id] {
			const auto it = self->hotkeys_.find(id);
			if (it != self->hotkeys_.end())
				self->run(it->second);
		},
		Qt::QueuedConnection);
}

QString QuickRunner::hotkeyText(QuickAction a) const
{
	const auto it = ids_.find(a);
	return it == ids_.end() ? QString() : obsctl::hotkeyText(it->second);
}

QString QuickRunner::note(QuickAction a) const
{
	if (a == QuickAction::RunAd) {
		if (adTimer_.isActive()) {
			const int left = adTimer_.remainingTime() / 1000;
			return QString::fromStdString(formatDuration(left));
		}
		return QString::fromStdString(formatDuration(layout_.ad.lengthSeconds));
	}
	if (a == QuickAction::SaveReplay && obsctl::replayBufferActive()) {
		const int s = obsctl::replayBufferSeconds();
		return s > 0 ? T("Actions.Seconds").arg(s) : QString();
	}
	return QString();
}

bool QuickRunner::isActive(QuickAction a) const
{
	switch (a) {
	case QuickAction::PauseAlerts: {
		const QueueView &q = LiveService::instance().queue();
		return q.valid && q.paused && !q.brb;
	}
	case QuickAction::Brb:
		return brbOn_;
	case QuickAction::MuteMic:
		return obsctl::micMuted();
	case QuickAction::StartRecording:
		return obsctl::recording();
	case QuickAction::HideChatOverlay:
		return chatHidden_;
	case QuickAction::RunAd:
		return adTimer_.isActive();
	default:
		return false;
	}
}

bool QuickRunner::canRun(QuickAction a) const
{
	if (a == QuickAction::SaveReplay)
		return obsctl::replayBufferActive();
	if (a == QuickAction::ShoutOut)
		return LiveService::instance().canRun(a) && !lastRaidQid().isEmpty();
	if (a == QuickAction::ReplayAlert) {
		const QueueView &q = LiveService::instance().queue();
		return LiveService::instance().canRun(a) && (!q.played.empty() || q.now.has_value());
	}
	return LiveService::instance().canRun(a);
}

QString QuickRunner::lastRaidQid() const
{
	const QueueView &q = LiveService::instance().queue();
	if (q.now && q.now->kind == AlertKind::Raid && !q.now->test)
		return QString::fromStdString(q.now->qid);
	for (const QueueEntry &e : q.played)
		if (e.kind == AlertKind::Raid && !e.test)
			return QString::fromStdString(e.qid);
	return QString();
}

QString QuickRunner::brbScene() const
{
	if (!layout_.brbScene.empty())
		return QString::fromStdString(layout_.brbScene);
	return obsctl::findScene({QStringLiteral("Be right back"), QStringLiteral("BRB"), T("Scenes.Brb")});
}

void QuickRunner::toggleBrb()
{
	const bool on = !brbOn_;
	const QString scene = brbScene();
	if (on) {
		sceneBeforeBrb_ = obsctl::programScene();
		if (!scene.isEmpty())
			obsctl::setProgramScene(scene);
	} else if (!sceneBeforeBrb_.isEmpty() && obsctl::programScene() == scene) {
		obsctl::setProgramScene(sceneBeforeBrb_);
	}
	brbOn_ = on;
	// BluFox holds the alerts and starts the BRB countdown (when connected).
	if (LiveService::instance().supports(LiveFeature::AlertQueue))
		LiveService::instance().setBrb(on);
	else if (scene.isEmpty())
		emit feedback(T("Action.Brb.NoScene"));
	emit changed();
}

void QuickRunner::runAd()
{
	const QString before = QString::fromStdString(layout_.ad.beforeScene);
	if (!before.isEmpty()) {
		sceneBeforeAd_ = obsctl::programScene();
		obsctl::setProgramScene(before);
	}
	LiveService::instance().runAd(layout_.ad.lengthSeconds);
	adTimer_.start(layout_.ad.lengthSeconds * 1000);
	emit changed();
}

void QuickRunner::run(QuickAction a)
{
	if (!canRun(a))
		return;
	LiveService &live = LiveService::instance();
	BluFoxApi &api = BluFoxApi::instance();
	switch (a) {
	case QuickAction::Marker:
		api.addMarker();
		break;
	case QuickAction::Clip:
		api.createClip();
		if (layout_.clip.alsoMarker)
			api.addMarker();
		break;
	case QuickAction::RunAd:
		if (!adTimer_.isActive())
			runAd();
		break;
	case QuickAction::PauseAlerts: {
		const QueueView &q = live.queue();
		live.setAlertsPaused(!(q.valid && q.paused));
		break;
	}
	case QuickAction::Brb:
		toggleBrb();
		break;
	case QuickAction::ReplayAlert: {
		const QueueView &q = live.queue();
		if (q.now)
			live.replay(QString::fromStdString(q.now->qid));
		else if (!q.played.empty())
			live.replay(QString::fromStdString(q.played.front().qid));
		break;
	}
	case QuickAction::ShoutOut:
		live.shoutOut(lastRaidQid());
		break;
	case QuickAction::MuteMic: {
		bool exists = false;
		const bool muted = obsctl::micMuted(&exists);
		if (exists)
			obsctl::setMicMuted(!muted);
		else
			emit feedback(T("Action.MuteMic.None"));
		break;
	}
	case QuickAction::SaveReplay:
		obsctl::saveReplay();
		break;
	case QuickAction::HideChatOverlay: {
		const bool hide = !chatHidden_;
		if (obsctl::setChatOverlaysVisible(!hide))
			chatHidden_ = hide;
		else
			emit feedback(T("Action.HideChat.None"));
		break;
	}
	case QuickAction::TestAlert:
		live.testAlert();
		break;
	case QuickAction::StartRecording:
		if (obsctl::recording())
			obsctl::stopRecording();
		else
			obsctl::startRecording();
		break;
	case QuickAction::StartPoll:
	case QuickAction::Giveaway:
	case QuickAction::ShieldMode:
	case QuickAction::EmoteOnly:
	case QuickAction::Prediction:
	case QuickAction::SkipSong:
	case QuickAction::Raid:
	case QuickAction::GoalPlusOne:
		// Not offered until BluFox has their routes (canRun is false).
		break;
	}
	emit changed();
}

} // namespace blufox
