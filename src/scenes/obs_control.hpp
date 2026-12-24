// SPDX-License-Identifier: GPL-2.0-or-later
// What the dock does in OBS itself, through OBS's own APIs: scenes, Studio
// Mode, transitions, the items of a scene, recording, the replay buffer, the
// mic, CPU, and pictures of scenes for the dock's tiles. Everything here runs
// on the UI thread (the frontend API needs it) and changes only what the
// streamer asked for with a click.
#pragma once

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

#include <obs.h>

namespace blufox {

namespace obsctl {

// OBS's scenes in its order.
QStringList sceneNames();
QString programScene();
// The scene in Studio Mode's preview (empty when Studio Mode is off).
QString previewScene();
void setProgramScene(const QString &name);
void setPreviewScene(const QString &name);
// The first scene whose name says it is the one ("BRB", "Be right back", …),
// matched case-insensitively against the candidates; empty when none.
QString findScene(const QStringList &candidates);

bool studioMode();
void setStudioMode(bool on);
// Studio Mode: the preview goes on air with the current transition.
void transitionToProgram();

struct TransitionInfo {
	QString name;
	bool fixed = false; // no length of its own (Cut, a stinger)
};
QVector<TransitionInfo> transitions();
QString currentTransition();
void setTransition(const QString &name);
int transitionMs();
void setTransitionMs(int ms);

// The top items of a scene, top first, as the Scenes tab lists them.
struct SceneItemInfo {
	int64_t id = 0;
	QString name;
	QString icon;          // line icon name
	QString overlayKindId; // "alerts", "goal", "chat", … for BluFox overlays; empty otherwise
	bool visible = true;
};
QVector<SceneItemInfo> sceneItems(const QString &scene);
void setItemVisible(const QString &scene, int64_t id, bool visible);
// BluFox chat overlays in the program scene: shown (true) or hidden; returns
// false when there are none.
bool setChatOverlaysVisible(bool visible, bool *wasVisible = nullptr);

// A picture of a scene (or any source) at 'width' x 'height' pixels, drawn
// by OBS's renderer. Null when the scene is gone or has no size.
QImage sceneImage(const QString &scene, int width, int height);

// Recording and the replay buffer.
bool recording();
bool recordingPaused();
void startRecording();
void stopRecording();
QString recordingFolder();
quint64 recordingBytes();
bool replayBufferActive();
void startReplayBuffer();
void stopReplayBuffer();
void saveReplay();
int replayBufferSeconds(); // OBS's "Maximum replay time"; 0 unknown
QString lastReplay();

// Mic/Aux (OBS's first mic channel): muted, or false when there is none.
bool micMuted(bool *exists = nullptr);
void setMicMuted(bool muted);

// The audio sources the health sheet's mixer shows: OBS's own channels
// (Desktop, Mic/Aux) and the audio sources of the program scene.
struct AudioInfo {
	QString name;
	QString icon;
	bool muted = false;
};
QVector<AudioInfo> audioSources();
obs_source_t *audioSourceByName(const QString &name); // a new reference, or null
void setMuted(const QString &name, bool muted);

// Mics and cameras the scenes use, by their OBS names (for "Before you start").
QStringList micSources();
QStringList cameraSources();

// CPU use of this PC in percent, -1 until there are two readings.
double cpuPercent();

// The text of a hotkey's first binding in OBS ("F7", "Ctrl+Shift+M"), or
// empty when it has none.
QString hotkeyText(obs_hotkey_id id);

} // namespace obsctl

} // namespace blufox
