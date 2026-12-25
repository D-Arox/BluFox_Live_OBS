// SPDX-License-Identifier: GPL-2.0-or-later
/*
BluFox Live for OBS
Copyright (C) 2026 Arox

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include "multistream/config.hpp"
#include "multistream/output_manager.hpp"
#include "multistream/speed_test.hpp"
#include "net/blufox_api.hpp"
#include "net/http_client.hpp"
#include "net/live_service.hpp"
#include "net/ingest_probe.hpp"
#include "net/update_check.hpp"
#include "net/updater.hpp"
#include "scenes/scene_snapshots.hpp"
#include "scenes/scene_sync.hpp"
#include "scenes/vertical_canvas.hpp"
#include "secrets/secret_worker.hpp"
#include "ui/dock.hpp"
#include "ui/i18n.hpp"
#include "ui/quick_runner.hpp"
#include "ui/settings_dialog.hpp"
#include "ui/theme.hpp"
#include "ui/wizard.hpp"

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

MODULE_EXPORT const char *obs_module_name(void)
{
	return "BluFox Live";
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("Module.Description");
}

using namespace blufox;

namespace {

constexpr const char *kDockId = "blufox-live-dock";
constexpr const char *kChatDockId = "blufox-live-chat";
QPointer<BluFoxDock> g_dock;
QPointer<ChatDockWidget> g_chatDock;
bool g_shutDown = false;

QWidget *mainWindow()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

// Stop outputs first, then release them, then stop the network thread.
void shutdownPlugin()
{
	if (g_shutDown)
		return;
	g_shutDown = true;
	SpeedTest::instance().cancel();
	QuickRunner::instance().shutdown();
	LiveService::instance().shutdown();
	SceneSnapshots::instance().stop();
	SceneSync::instance().setPolling(false);
	OutputManager::instance().setFrontendReady(false);
	OutputManager::instance().releaseAll();
	// after the outputs: a destination may have streamed the vertical picture
	VerticalCanvas::instance().shutdown();
	BluFoxApi::instance().shutdown();
	Updater::instance().shutdown();
	waitForProbes();
	HttpClient::instance().shutdown();
	secrets::Worker::instance().shutdown();
}

void onFrontendEvent(enum obs_frontend_event event, void *)
{
	OutputManager &om = OutputManager::instance();
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		om.setFrontendReady(true);
		Config::instance().warmUp(&om);
		BluFoxApi::instance().loadStoredToken();
		BluFoxApi::instance().setPolling(true);
		SceneSync::instance().setPolling(true);
		// The quick actions as OBS hotkeys (bound in OBS -> Settings -> Hotkeys).
		QuickRunner::instance().registerHotkeys();
		// Pictures of the scenes for the dock's tiles, drawn between OBS's frames.
		SceneSnapshots::instance().start();
		if (!Config::instance().wizardDone) {
			// First run: show the dock (OBS adds new docks hidden) and the wizard.
			for (QWidget *w = g_dock; w; w = w->parentWidget()) {
				if (auto *dw = qobject_cast<QDockWidget *>(w)) {
					dw->setVisible(true);
					break;
				}
			}
			QTimer::singleShot(1500, mainWindow(), [] { SetupWizard::showWizard(mainWindow()); });
		}
		// The chat dock: while it is open, the main dock's Chat tab hides.
		for (QWidget *w = g_chatDock; w; w = w->parentWidget()) {
			if (auto *dw = qobject_cast<QDockWidget *>(w)) {
				QObject::connect(dw, &QDockWidget::visibilityChanged, g_dock, [dw](bool) {
					if (g_dock)
						g_dock->setChatDocked(dw->isVisible());
				});
				if (g_dock)
					g_dock->setChatDocked(dw->isVisible());
				if (g_chatDock)
					QObject::connect(g_chatDock->panel(), &ChatPanel::showInMainDock, dw,
							 &QDockWidget::hide);
				break;
			}
		}
		Updater::instance().cleanUp();
		QTimer::singleShot(10000, mainWindow(), [] { UpdateCheck::instance().checkIfDue(); });
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
		// The upload test uses the same Twitch key: it must never run next to a real stream.
		SpeedTest::instance().cancel();
		om.onMainStarting();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		om.onMainStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		om.onMainStopping();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		om.onMainStopped();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		SceneSync::instance().collectionChanged();
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		// the vertical picture shows the program scene's vertical scene
		VerticalCanvas::instance().follow();
		if (g_dock)
			g_dock->scenesChanged();
		break;
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
		// The live view's scene tiles and the Scenes tab follow OBS.
		if (g_dock)
			g_dock->scenesChanged();
		break;
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_SAVED:
		if (g_dock)
			g_dock->obsEvent(event);
		break;
	case OBS_FRONTEND_EVENT_THEME_CHANGED:
		if (g_dock)
			g_dock->applyTheme();
		if (g_chatDock)
			g_chatDock->applyTheme();
		break;
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
	case OBS_FRONTEND_EVENT_EXIT:
		shutdownPlugin();
		break;
	default:
		break;
	}
}

} // namespace

bool obs_module_load(void)
{
	// The dock's own fonts (Inter, Space Grotesk), before the dock is made.
	if (char *font = obs_module_file("fonts/Inter-Regular.ttf")) {
		loadBrandFonts(QFileInfo(QString::fromUtf8(font)).absolutePath());
		bfree(font);
	}
	HttpClient::instance().start();
	secrets::Worker::instance().start();
	Config::instance().load();

	g_dock = new BluFoxDock();
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("Dock.Title"), g_dock)) {
		delete g_dock;
		obs_log(LOG_WARNING, "could not add the dock");
	}
	g_chatDock = new ChatDockWidget();
	if (!obs_frontend_add_dock_by_id(kChatDockId, obs_module_text("Chat.DockTitle"), g_chatDock)) {
		delete g_chatDock;
		obs_log(LOG_WARNING, "could not add the chat dock");
	}

	auto *platforms =
		static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(obs_module_text("Menu.Platforms")));
	QObject::connect(platforms, &QAction::triggered, [] { SettingsDialog::showSettings(mainWindow()); });
	auto *wizard = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(obs_module_text("Menu.Wizard")));
	QObject::connect(wizard, &QAction::triggered, [] { SetupWizard::showWizard(mainWindow()); });

	// Go Live / End reports to BluFox (only when signed in): just the state.
	QObject::connect(&OutputManager::instance(), &OutputManager::liveChanged, &BluFoxApi::instance(),
			 [](bool live) {
				 if (!live) {
					 BluFoxApi::instance().reportEnd();
					 return;
				 }
				 BluFoxApi::instance().reportLive();
			 });

	obs_frontend_add_event_callback(onFrontendEvent, nullptr);
	obs_log(LOG_INFO, "loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	// After OBS_FRONTEND_EVENT_EXIT the frontend has already dropped all
	// callbacks; removing ours again would only log an error.
	if (!g_shutDown)
		obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
	shutdownPlugin();
	obs_log(LOG_INFO, "unloaded");
}
