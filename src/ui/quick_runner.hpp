// SPDX-License-Identifier: GPL-2.0-or-later
// Runs the quick actions, from the dock, the mini bar and OBS hotkeys alike.
// Each of the 20 actions is an OBS hotkey ("BluFox Live: Marker", …) that the
// streamer binds in OBS → Settings → Hotkeys; the bindings are saved in the
// plugin's own file next to its settings.
#pragma once

#include "../core/quick_actions.hpp"

#include <obs.h>

#include <QObject>
#include <QString>
#include <QTimer>

#include <map>

namespace blufox {

class QuickRunner : public QObject {
	Q_OBJECT

public:
	static QuickRunner &instance();

	// After OBS has loaded (hotkeys and the frontend are ready).
	void registerHotkeys();
	void saveHotkeys();
	void shutdown();

	const QuickActionLayout &layout() const { return layout_; }
	void setLayout(const QuickActionLayout &layout);

	bool canRun(QuickAction a) const;
	void run(QuickAction a);
	// The hotkey bound in OBS, e.g. "F7"; empty when none.
	QString hotkeyText(QuickAction a) const;
	// A note on the tile: "3:00" for Run ad.
	QString note(QuickAction a) const;
	// Shown as switched on (alerts paused, BRB on, mic muted, recording …).
	bool isActive(QuickAction a) const;

	// The most recent real raid's queue id, for Shout-out.
	QString lastRaidQid() const;
	// The goal overlay Goal +1 adds to: the one picked, or the only one.
	QString goalOverlay() const;

signals:
	void changed();
	// A plain-language answer for the dock ("Marker set", "Works while you are live").
	void feedback(const QString &text);
	// The action needs a choice only the streamer can make (the prediction's
	// winner, draw or end the giveaway): the dock shows the choices.
	void choiceNeeded(QuickAction a);
	// The action's settings are missing (a poll without a question): the
	// dock opens the quick action editor on it.
	void settingsNeeded(QuickAction a);
	// Raid without a channel set: the dock asks for one.
	void raidTargetNeeded();

private:
	QuickRunner();
	static void hotkeyPressed(void *data, obs_hotkey_id id, obs_hotkey_t *key, bool pressed);
	void runAd();
	void toggleBrb();
	void updateWanted();
	QString brbScene() const;

	QuickActionLayout layout_;
	std::map<obs_hotkey_id, QuickAction> hotkeys_;
	std::map<QuickAction, obs_hotkey_id> ids_;
	bool registered_ = false;
	QString sceneBeforeAd_;
	QString sceneBeforeBrb_;
	bool brbOn_ = false;
	bool chatHidden_ = false;
	QTimer adTimer_;
};

} // namespace blufox
