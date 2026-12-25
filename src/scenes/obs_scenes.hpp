// SPDX-License-Identifier: GPL-2.0-or-later
// "Build my scenes" on the OBS side: the devices OBS can see (through OBS's
// own source properties, so the names are the real ones on this PC), and
// building or updating the scenes of the "BluFox Live" scene collection.
//
// Safety:
// - A build creates a NEW scene collection; the streamer's own collections
//   are never edited. Updating only ever touches scenes and items the builder
//   made (marked in their private settings), and an item the streamer moved,
//   resized or removed in OBS stays as they left it (core/scene_ownership).
// - Overlay links (with the streamer's personal key) go only into browser
//   source settings inside OBS. They are never logged.
// - Everything here runs on the UI thread (the frontend API needs it).
#pragma once

#include "layout.hpp"

#include "../core/scene_plan.hpp"

#include <QString>
#include <QStringList>
#include <QVector>

#include <obs.h>

#include <functional>
#include <vector>

namespace blufox {

struct DeviceItem {
	QString name;  // as OBS lists it ("Logitech C920 HD Pro Webcam")
	QString value; // the property value OBS stores
};

struct GameItem {
	GameMode mode = GameMode::None;
	QString name;
	QString sub;
	QString window; // GameMode::Window: game capture's "window" value
};

// What this OBS offers, and what is missing on this system (said honestly in
// the Devices step).
struct DeviceLists {
	QVector<DeviceItem> cameras;
	QVector<DeviceItem> mics;
	QVector<GameItem> games; // first: the recommended one
	QStringList missing;     // locale keys of things this platform can't do
	bool cameraSupported = false;
	bool micSupported = false;
};

DeviceLists listDevices();

struct BuildChoices {
	std::vector<SceneTemplate> templates;
	QString camera; // empty: no camera
	QString cameraName;
	QString mic; // empty: leave the mic alone
	GameItem game;
};

PlanInput planInput(const BuildChoices &c, const Layout &layout);

// The collections OBS has, and the current one.
QStringList sceneCollections();
QString currentSceneCollection();
bool outputsActive(); // streaming, recording or the replay buffer

// The name a new collection gets, given what exists ("BluFox Live 2").
QString newCollectionName(const QString &base);

// Builds into the CURRENT scene collection, one scene at a time, so the dialog
// can show progress between steps. Make one after switching to (or creating)
// the target collection.
class SceneWriter {
public:
	SceneWriter(const BuildChoices &choices, const Layout &layout, bool freshCollection);
	~SceneWriter();
	SceneWriter(const SceneWriter &) = delete;
	SceneWriter &operator=(const SceneWriter &) = delete;

	const PlanResult &plan() const { return plan_; }
	int sceneCount() const { return int(plan_.scenes.size()); }
	// Builds (or updates) scene 'index' of the plan. Returns false on failure.
	bool writeScene(int index);
	// After the last scene: the global audio, the transition, the default
	// empty scene of a new collection goes, the first scene is shown, saved.
	void finish();
	// Cancel: removes every scene and source this writer made.
	void rollback();
	QString sceneName(int index) const;

private:
	obs_source_t *sharedSource(const PlannedPart &part, SceneTemplate tpl);
	obs_source_t *findOwnScene(SceneTemplate tpl);
	void place(obs_sceneitem_t *item, const PlannedPart &part);

	BuildChoices choices_;
	Layout layout_;
	bool fresh_;
	PlanResult plan_;
	std::vector<obs_source_t *> made_;       // sources made by this writer (refs held)
	std::vector<obs_source_t *> madeScenes_; // scenes made by this writer (refs held)
	QStringList defaultScenes_;              // a fresh collection's own empty scene(s)
	obs_source_t *firstScene_ = nullptr;     // weak
	uint32_t canvasW_ = 1920, canvasH_ = 1080;
};

// One builder scene in the report: its name in OBS, the overlay pages the
// layout puts in it, and how many of its parts applying would add, move or
// take out.
struct SceneReport {
	QString name;
	SceneTemplate tpl = SceneTemplate::Gameplay;
	int overlays = 0;
	int changes = 0;
};

// What applying a layout to the current "BluFox Live" collection would do,
// and doing it. Only scenes and items the builder made are touched; positions
// the streamer changed are kept.
struct ApplyReport {
	QStringList added; // overlay kinds' locale keys ("Scenes.Part.goal")
	QStringList removed;
	int keptMoved = 0;
	int repositioned = 0; // the builder's own items that get a new place
	int linksUpdated = 0;
	int transitions = 0;           // scenes whose transition becomes BluFox's
	int scenes = 0;                // builder scenes found
	QVector<SceneReport> perScene; // in OBS's scene order
	// The vertical picture: 1 it would be turned on, -1 off, 0 no change (scenes/vertical_canvas.hpp).
	int vertical = 0;
	bool changes() const
	{
		return !added.isEmpty() || !removed.isEmpty() || repositioned > 0 || transitions > 0 || vertical != 0;
	}
};

// Dry run (dryRun = true) tells what would change; otherwise it changes it.
ApplyReport applyLayout(const Layout &layout, bool dryRun);

// Puts new overlay links (a link made again in BluFox) into the builder's
// browser sources of the current collection. Returns how many changed.
int refreshOverlayLinks(const Layout &layout);

// Private sources for the dialog's live previews: never part of a scene
// collection, never saved, gone when the dialog closes (and before a build,
// so a camera is free for the real source).
class PreviewKit {
public:
	PreviewKit() = default;
	~PreviewKit();
	PreviewKit(const PreviewKit &) = delete;
	PreviewKit &operator=(const PreviewKit &) = delete;

	obs_source_t *camera(const QString &device); // weak use only; null: none
	obs_source_t *mic(const QString &device);
	// A private scene with the plan's parts (camera, game picture only on
	// Windows, the overlay pages, text), shown while it is the current one.
	obs_source_t *scene(const ScenePlan &plan, const BuildChoices &choices, const Layout &layout);
	void clear();

private:
	obs_source_t *keep(obs_source_t *s, const QString &key);
	obs_source_t *find(const QString &key) const;
	void showOnly(obs_source_t *s);

	std::vector<std::pair<QString, obs_source_t *>> sources_; // owned refs
	obs_source_t *scene_ = nullptr;                           // owned ref
	obs_source_t *shown_ = nullptr;                           // weak, one inc_showing
	QString sceneKey_;
};

// True when the current collection has scenes made by the builder.
bool currentHasBuilderScenes();

// The overlay kinds placed in the current collection by the builder.
std::vector<OverlayKind> placedOverlayKinds();

} // namespace blufox
