// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_sync.hpp"

#include "../multistream/config.hpp"
#include "../net/blufox_api.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace blufox {

namespace {

constexpr int kPollMs = 60000;

} // namespace

SceneSync &SceneSync::instance()
{
	static SceneSync *sync = new SceneSync();
	return *sync;
}

SceneSync::SceneSync()
{
	timer_.setInterval(kPollMs);
	connect(&timer_, &QTimer::timeout, this, [this] {
		if (scenesBuilt() && BluFoxApi::instance().liveAvailable())
			fetch();
	});
	// The first look once BluFox answers (and the scenes exist): no minute's wait.
	connect(&BluFoxApi::instance(), &BluFoxApi::summaryUpdated, this, [this] {
		if (polling_ && !hasLayout_ && !inFlight_ && scenesBuilt() && BluFoxApi::instance().liveAvailable())
			fetch();
	});
	connect(&BluFoxApi::instance(), &BluFoxApi::signedInChanged, this, [this](bool signedIn) {
		if (!signedIn) {
			// The links belong to that connection's channel: forget them here.
			hasLayout_ = false;
			layout_ = Layout();
			offered_ = ApplyReport();
			overlaysNotice_ = false;
			emit changed();
		}
	});
}

void SceneSync::setPolling(bool on)
{
	polling_ = on;
	if (on)
		timer_.start();
	else
		timer_.stop();
}

bool SceneSync::scenesBuilt() const
{
	return !Config::instance().scenesCollection.isEmpty();
}

bool SceneSync::scenesOpen() const
{
	const QString name = Config::instance().scenesCollection;
	return !name.isEmpty() && currentSceneCollection() == name && currentHasBuilderScenes();
}

void SceneSync::fetch(std::function<void(bool)> done)
{
	if (inFlight_) {
		if (done)
			QTimer::singleShot(500, this, [this, done] { fetch(done); });
		return;
	}
	inFlight_ = true;
	BluFoxApi::instance().fetchLayout(this, [this, done](int status, const QByteArray &body) {
		inFlight_ = false;
		Layout parsed;
		if (status == 200 && parseLayout(body, parsed)) {
			layout_ = parsed;
			hasLayout_ = true;
			error_ = LayoutError::None;
			onLayout();
		} else if (status == 403) {
			const QJsonObject o = QJsonDocument::fromJson(body).object();
			error_ = o["error"].toString() == QLatin1String("insufficient_scope")
					 ? LayoutError::NeedsReconnect
					 : LayoutError::NotAllowed;
		} else {
			error_ = LayoutError::Unreachable;
		}
		emit changed();
		if (done)
			done(error_ == LayoutError::None);
	});
}

void SceneSync::onLayout()
{
	Config &cfg = Config::instance();
	if (!scenesOpen()) {
		offered_ = ApplyReport();
		return;
	}
	// New links (made again in BluFox): straight into the browser sources.
	if (refreshOverlayLinks(layout_) > 0)
		overlaysNotice_ = true;
	if (!layout_.overlaysChangedAt.isEmpty() && layout_.overlaysChangedAt > cfg.scenesOverlaysSeen) {
		if (!cfg.scenesOverlaysSeen.isEmpty())
			overlaysNotice_ = true;
		else {
			// first look after a build from an older version: nothing to tell
			cfg.scenesOverlaysSeen = layout_.overlaysChangedAt;
			cfg.save();
		}
	}
	offered_ = ApplyReport();
	if (layout_.version > cfg.scenesLayoutVersion && layout_.version != cfg.scenesLayoutDismissed) {
		offered_ = blufox::applyLayout(layout_, true);
		if (offered_.scenes > 0 && !offered_.changes()) {
			// Nothing in it would change these scenes: nothing to ask.
			cfg.scenesLayoutVersion = layout_.version;
			cfg.save();
			offered_ = ApplyReport();
		}
	}
}

bool SceneSync::layoutOffered() const
{
	const Config &cfg = Config::instance();
	return hasLayout_ && scenesOpen() && layout_.version > cfg.scenesLayoutVersion &&
	       layout_.version != cfg.scenesLayoutDismissed && offered_.scenes > 0 && offered_.changes();
}

void SceneSync::applyLayout()
{
	if (!layoutOffered())
		return;
	blufox::applyLayout(layout_, false);
	Config &cfg = Config::instance();
	cfg.scenesLayoutVersion = layout_.version;
	cfg.scenesOverlaysSeen = layout_.overlaysChangedAt;
	cfg.save();
	offered_ = ApplyReport();
	overlaysNotice_ = false;
	emit changed();
}

void SceneSync::dismissLayout()
{
	Config &cfg = Config::instance();
	cfg.scenesLayoutDismissed = layout_.version;
	cfg.save();
	offered_ = ApplyReport();
	emit changed();
}

void SceneSync::acknowledgeOverlays()
{
	Config &cfg = Config::instance();
	if (!layout_.overlaysChangedAt.isEmpty())
		cfg.scenesOverlaysSeen = layout_.overlaysChangedAt;
	cfg.save();
	overlaysNotice_ = false;
	emit changed();
}

void SceneSync::builtInto(const QString &collection)
{
	Config &cfg = Config::instance();
	cfg.scenesCollection = collection;
	if (hasLayout_) {
		cfg.scenesLayoutVersion = layout_.version;
		cfg.scenesOverlaysSeen = layout_.overlaysChangedAt;
	}
	cfg.save();
	offered_ = ApplyReport();
	overlaysNotice_ = false;
	emit changed();
}

void SceneSync::collectionChanged()
{
	if (hasLayout_)
		onLayout();
	emit changed();
}

} // namespace blufox
