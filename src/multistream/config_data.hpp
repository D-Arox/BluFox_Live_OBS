// SPDX-License-Identifier: GPL-2.0-or-later
// The settings file: one versioned JSON file, written atomically (temp file
// + rename through QSaveFile) with a backup copy next to it. Only needs
// QtCore, so the load/save round trip is unit tested.
//
// Stream keys and the BluFox token are never part of this file.
#pragma once

#include "../core/platforms.hpp"
#include "../core/quality.hpp"

#include <QByteArray>
#include <QString>
#include <QVector>

namespace blufox {

constexpr int kConfigVersion = 1;

struct Destination {
	QString id; // random, used for the credential store account name
	Platform platform = Platform::Custom;
	QString name; // shown in the dock; defaults to the platform name
	QString server;
	bool enabled = true;
	bool startWithObs = true;
	EncoderMode encoderMode = EncoderMode::Auto;
	QString encoderId = QStringLiteral("obs_x264");
	int bitrateKbps = 6000;
	int height = 1080;
	int audioKbps = 160;
	int audioTrack = 1;   // 1..6, OBS's audio tracks
	int delaySeconds = 0; // stream delay for this output only
	QString canvasUuid;   // empty: the main canvas

	QString displayName() const;
};

struct ConfigData {
	int version = kConfigVersion;
	QVector<Destination> destinations;
	bool wizardDone = false;
	int uploadKbps = 0; // 0: unknown
	// The upload test carried uploadKbps cleanly, so the upload is at least
	// that (it may be faster). False: it is the line's limit as measured.
	bool uploadAtLeast = false;
	bool updateCheckEnabled = true;
	qint64 lastUpdateCheck = 0;
	QString lastSeenTag;
	bool dockChatOpen = true; // the dock's chat section is open (dock only, never on stream)
	// Beta updates (pre-releases): -1 not chosen yet (then on only when the
	// running version is a pre-release), 0 off, 1 on.
	int betaUpdates = -1;
	// Go live starts OBS's own stream too (the OBS stream row's switch).
	bool mainWithGoLive = true;
	bool dockDetailsOpen = false;
	// The dock's sidebar with its words (true) or as a slim rail of icons:
	// one choice for before the stream and one for while live (it folds
	// away when you go live until you open it there).
	bool dockRailOpen = true;
	bool dockRailOpenLive = false;
	// "Not now" on the Twitch quality note: the settings it was dismissed
	// for. The note comes back when they change.
	QString twitchNoteDismissed;
	// After an in-plugin update, the installer opens OBS again.
	bool reopenObsAfterUpdate = true;
	// "Build my scenes": the scene collection it made (empty: none yet), the
	// layout version from BluFox applied there, the one "Not now" was pressed
	// for, and the newest overlay change the dock already told about. No
	// overlay links here: those live only in OBS's scene collection.
	QString scenesCollection;
	int scenesLayoutVersion = 0;
	int scenesLayoutDismissed = 0;
	QString scenesOverlaysSeen;
	// Dock 4: the quick actions (core/quick_actions serializeQuickActions),
	// the scene Go live switches to first (empty: stay), the last stream's
	// end, length and peak viewers (for "Last stream …" and the recap's
	// change), saving a replay also makes a Twitch clip, the mini bar stays
	// on top, and the dock's size picked automatically or kept slim.
	QString quickActions;
	QString startScene;
	qint64 lastStreamEndedAt = 0; // ms since 1970, 0: none yet
	qint64 lastStreamSeconds = 0;
	int lastPeakViewers = -1;
	bool replayAlsoClip = false;
	bool miniBarOnTop = true;
};

QByteArray serializeConfig(const ConfigData &data);
// Returns false for anything that is not a settings object. Unknown fields
// are ignored, missing fields get their defaults, values are clamped.
bool parseConfig(const QByteArray &json, ConfigData &out);

// Writes 'path' atomically, then refreshes 'path.bak'.
bool saveConfigFile(const QString &path, const ConfigData &data);
// Reads 'path', or 'path.bak' if 'path' is missing or damaged.
bool loadConfigFile(const QString &path, ConfigData &out);

} // namespace blufox
