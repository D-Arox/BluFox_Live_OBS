// SPDX-License-Identifier: GPL-2.0-or-later
#include "vertical_canvas.hpp"

#include "../ui/i18n.hpp"

#include <obs-config.h>
#include <obs-frontend-api.h>
#include <obs.hpp>
#include <plugin-support.h>

#include <cmath>
#include <string>

// The canvas API came with libobs 31.1; obs_view_add2 (a view with its own
// video output) with 30.0. Builds against older headers leave the parts out.
#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(31, 1, 0)
#define BLUFOX_HAVE_CANVAS_API 1
#else
#define BLUFOX_HAVE_CANVAS_API 0
#endif
#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(30, 0, 0)
#define BLUFOX_HAVE_VIEW_VIDEO 1
#else
#define BLUFOX_HAVE_VIEW_VIDEO 0
#endif

namespace blufox {

namespace {

constexpr const char *kSceneTemplate = "blufox.template"; // the builder's scenes
constexpr const char *kItemKey = "blufox.key";            // the builder's items
constexpr const char *kVerticalScene = "blufox.vertical"; // a vertical scene: its template id
constexpr const char *kBrowserId = "browser_source";
constexpr uint32_t kWidth = uint32_t(kVerticalWidth);
constexpr uint32_t kHeight = uint32_t(kVerticalHeight);

QString privateString(obs_source_t *source, const char *key)
{
	OBSDataAutoRelease d = obs_source_get_private_settings(source);
	return d ? QString::fromUtf8(obs_data_get_string(d, key)) : QString();
}

void setPrivateString(obs_source_t *source, const char *key, const QString &value)
{
	OBSDataAutoRelease d = obs_source_get_private_settings(source);
	if (d)
		obs_data_set_string(d, key, value.toUtf8().constData());
}

// The source of the builder's item with this key in a scene (weak), or null.
obs_source_t *builderSource(obs_source_t *sceneSource, const char *key)
{
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	if (!scene)
		return nullptr;
	struct Find {
		const char *key;
		obs_source_t *found;
	} f{key, nullptr};
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			auto *f = static_cast<Find *>(param);
			OBSDataAutoRelease d = obs_sceneitem_get_private_settings(item);
			if (d && std::string(obs_data_get_string(d, kItemKey)) == f->key) {
				f->found = obs_sceneitem_get_source(item);
				return false;
			}
			return true;
		},
		&f);
	return f.found;
}

obs_video_info verticalVideoInfo()
{
	obs_video_info ovi = {};
	obs_get_video_info(&ovi);
	ovi.base_width = kWidth;
	ovi.base_height = kHeight;
	ovi.output_width = kWidth;
	ovi.output_height = kHeight;
	return ovi;
}

void place(obs_sceneitem_t *item, const Rect &r, const Crop &crop)
{
	obs_sceneitem_defer_update_begin(item);
	vec2 v;
	obs_sceneitem_set_alignment(item, OBS_ALIGN_LEFT | OBS_ALIGN_TOP);
	v.x = float(r.x);
	v.y = float(r.y);
	obs_sceneitem_set_pos(item, &v);
	obs_sceneitem_set_rot(item, 0.0f);
	// after the crop the source has the box's shape: stretching it to the box is exact
	obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_STRETCH);
	obs_sceneitem_set_bounds_alignment(item, OBS_ALIGN_CENTER);
	v.x = float(r.w);
	v.y = float(r.h);
	obs_sceneitem_set_bounds(item, &v);
	obs_sceneitem_crop c{crop.left, crop.top, crop.right, crop.bottom};
	obs_sceneitem_set_crop(item, &c);
	obs_sceneitem_defer_update_end(item);
}

} // namespace

VerticalCanvas &VerticalCanvas::instance()
{
	static VerticalCanvas v;
	return v;
}

VerticalCanvas::Mode VerticalCanvas::supportedMode()
{
	const uint32_t running = obs_get_version();
#if BLUFOX_HAVE_CANVAS_API
	if (running >= MAKE_SEMANTIC_VERSION(31, 1, 0))
		return Mode::Canvas;
#endif
#if BLUFOX_HAVE_VIEW_VIDEO
	if (running >= MAKE_SEMANTIC_VERSION(30, 0, 0))
		return Mode::View;
#endif
	(void)running;
	return Mode::None;
}

bool VerticalCanvas::ensureContainer()
{
	const Mode want = supportedMode();
	if (mode_ != Mode::None && mode_ == want)
		return true;
	if (want == Mode::None) {
		obs_log(LOG_INFO, "Vertical picture: not available in this OBS version");
		return false;
	}
	obs_video_info ovi = verticalVideoInfo();
#if BLUFOX_HAVE_CANVAS_API
	if (want == Mode::Canvas) {
		// a canvas saved with the scene collection comes back with it: take that one again
		struct Find {
			obs_canvas_t *found;
		} f{nullptr};
		obs_enum_canvases(
			[](void *param, obs_canvas_t *canvas) {
				auto *f = static_cast<Find *>(param);
				if (!(obs_canvas_get_flags(canvas) & MAIN) &&
				    std::string(obs_canvas_get_name(canvas)) == kVerticalName) {
					f->found = obs_canvas_get_ref(canvas);
					return false;
				}
				return true;
			},
			&f);
		obs_canvas_t *canvas = f.found;
		if (canvas) {
			obs_video_info cur = {};
			if (!obs_canvas_get_video_info(canvas, &cur) || cur.base_width != kWidth ||
			    cur.base_height != kHeight)
				obs_canvas_reset_video(canvas, &ovi);
		} else {
			// not MIX_AUDIO: the vertical stream takes OBS's own audio mix, so nothing plays twice
			canvas = obs_canvas_create(kVerticalName, &ovi, ACTIVATE | SCENE_REF);
		}
		if (!canvas) {
			obs_log(LOG_WARNING, "Vertical picture: OBS did not make the canvas");
			return false;
		}
		canvas_ = canvas;
		mode_ = Mode::Canvas;
		obs_log(LOG_INFO, "Vertical picture: canvas \"%s\" (1080x1920)", kVerticalName);
		return true;
	}
#endif
#if BLUFOX_HAVE_VIEW_VIDEO
	if (want == Mode::View) {
		view_ = obs_view_create();
		viewVideo_ = view_ ? obs_view_add2(view_, &ovi) : nullptr;
		if (!viewVideo_) {
			if (view_)
				obs_view_destroy(view_);
			view_ = nullptr;
			obs_log(LOG_WARNING, "Vertical picture: OBS did not make the 1080x1920 view");
			return false;
		}
		mode_ = Mode::View;
		obs_log(LOG_INFO, "Vertical picture: private scenes with a 1080x1920 view (OBS before 31.1)");
		return true;
	}
#endif
	(void)ovi;
	return false;
}

obs_source_t *VerticalCanvas::makeScene(const QString &name)
{
	const QByteArray n = name.toUtf8();
#if BLUFOX_HAVE_CANVAS_API
	if (mode_ == Mode::Canvas) {
		obs_scene_t *scene = obs_canvas_scene_create(static_cast<obs_canvas_t *>(canvas_), n.constData());
		return scene ? obs_scene_get_source(scene) : nullptr;
	}
#endif
	obs_scene_t *scene = obs_scene_create_private(n.constData());
	return scene ? obs_scene_get_source(scene) : nullptr;
}

void VerticalCanvas::show(obs_source_t *scene)
{
	shown_ = scene;
#if BLUFOX_HAVE_CANVAS_API
	if (mode_ == Mode::Canvas && canvas_) {
		obs_canvas_set_channel(static_cast<obs_canvas_t *>(canvas_), 0, scene);
		return;
	}
#endif
	if (mode_ == Mode::View && view_)
		obs_view_set_source(view_, 0, scene);
}

void VerticalCanvas::clearScenes()
{
	show(nullptr);
	fitted_.clear();
	for (auto &s : scenes_) {
#if BLUFOX_HAVE_CANVAS_API
		if (mode_ == Mode::Canvas)
			obs_canvas_scene_remove(obs_scene_from_source(s.second));
#endif
		obs_source_release(s.second);
	}
	scenes_.clear();
	for (obs_source_t *src : sources_)
		obs_source_release(src);
	sources_.clear();
#if BLUFOX_HAVE_CANVAS_API
	// scenes this class made in an earlier session (saved with the collection)
	if (mode_ == Mode::Canvas && canvas_) {
		std::vector<obs_source_t *> old;
		obs_canvas_enum_scenes(
			static_cast<obs_canvas_t *>(canvas_),
			[](void *param, obs_source_t *src) {
				if (!privateString(src, kVerticalScene).isEmpty())
					static_cast<std::vector<obs_source_t *> *>(param)->push_back(src);
				return true;
			},
			&old);
		for (obs_source_t *src : old)
			obs_canvas_scene_remove(obs_scene_from_source(src));
	}
#endif
}

void VerticalCanvas::build(const Layout &layout)
{
	const std::vector<PlanOverlay> overlays = planOverlays(layout);
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *landscape = list.sources.array[i];
		const auto tpl = parseTemplateId(privateString(landscape, kSceneTemplate).toStdString());
		if (!tpl)
			continue;
		bool done = false;
		for (const auto &s : scenes_)
			done = done || s.first == *tpl;
		if (done)
			continue;
		const LayoutVerticalScene *vs = findVerticalScene(layout, *tpl);
		if (!vs)
			continue;
		obs_source_t *game = builderSource(landscape, "game");
		obs_source_t *camera = builderSource(landscape, "camera");
		const VerticalScenePlan plan = planVerticalScene(verticalSceneIn(*vs), overlays, game != nullptr);
		const QString name = QStringLiteral("%1 · %2").arg(QString::fromLatin1(kVerticalName),
								   T(QString::fromStdString(templateNameKey(*tpl))));
		obs_source_t *sceneSource = makeScene(name);
		if (!sceneSource)
			continue;
		setPrivateString(sceneSource, kVerticalScene, QString::fromLatin1(templateId(*tpl)));
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		scenes_.emplace_back(*tpl, sceneSource);
		for (const VerticalPart &part : plan.parts) {
			obs_source_t *src = nullptr;
			QString url;
			switch (part.role) {
			case VerticalRole::Game:
				src = game;
				break;
			case VerticalRole::Camera:
				// the builder makes one camera; a second box shows the same camera
				src = camera;
				break;
			case VerticalRole::Overlay:
				for (const LayoutVerticalItem &it : vs->items)
					if (it.overlayId.toStdString() == part.overlayId)
						url = it.url;
				break;
			case VerticalRole::Layers:
				url = vs->layersUrl;
				break;
			case VerticalRole::Screen:
				url = vs->screenUrl;
				break;
			}
			if (!url.isEmpty()) {
				OBSDataAutoRelease st = obs_data_create();
				obs_data_set_string(st, "url", url.toUtf8().constData());
				// exactly the vertical canvas (no scaling), its frame rate, running while hidden
				obs_data_set_int(st, "width", kWidth);
				obs_data_set_int(st, "height", kHeight);
				obs_data_set_bool(st, "fps_custom", false);
				obs_data_set_bool(st, "shutdown", false);
				obs_data_set_bool(st, "restart_when_active", false);
				// sounds stay with the landscape pages (OBS's audio mix): this copy is muted
				obs_data_set_bool(st, "reroute_audio", true);
				src = obs_source_create_private(kBrowserId, "BluFox vertical overlay", st);
				if (!src)
					continue;
				obs_source_set_muted(src, true);
				sources_.push_back(src);
			}
			if (!src)
				continue;
			obs_sceneitem_t *item = obs_scene_add(scene, src);
			if (!item)
				continue;
			OBSDataAutoRelease d = obs_sceneitem_get_private_settings(item);
			if (d)
				obs_data_set_string(d, kItemKey, part.key.c_str());
			if (part.role == VerticalRole::Game || part.role == VerticalRole::Camera)
				fitted_.push_back({item, part.rect, part.hasCrop, part.crop});
			else
				place(item, part.rect, Crop{});
			obs_sceneitem_set_visible(item, !part.hidden);
		}
	}
	obs_frontend_source_list_free(&list);
	fitCameras();
}

void VerticalCanvas::fitCameras()
{
	for (const Fitted &f : fitted_) {
		obs_source_t *src = obs_sceneitem_get_source(f.item);
		double w = src ? obs_source_get_width(src) : 0;
		double h = src ? obs_source_get_height(src) : 0;
		// not running yet: a 16:9 picture until it reports its size
		if (w <= 0 || h <= 0) {
			w = 1920;
			h = 1080;
		}
		place(f.item, f.rect, coverCrop(w, h, f.rect, f.hasCrop, f.crop));
	}
}

void VerticalCanvas::apply(const Layout &layout)
{
	if (!layout.verticalOn) {
		if (active())
			obs_log(LOG_INFO, "Vertical picture: turned off in BluFox");
		shutdown();
		appliedVersion_ = layout.version;
		return;
	}
	if (!ensureContainer())
		return;
	clearScenes();
	build(layout);
	appliedVersion_ = layout.version;
	obs_log(LOG_INFO, "Vertical picture: %d scenes", int(scenes_.size()));
	follow();
}

void VerticalCanvas::follow()
{
	if (!active() || scenes_.empty())
		return;
	OBSSourceAutoRelease program = obs_frontend_get_current_scene();
	const auto tpl = program ? parseTemplateId(privateString(program, kSceneTemplate).toStdString()) : std::nullopt;
	obs_source_t *next = shown_ ? shown_ : scenes_.front().second;
	if (tpl)
		for (const auto &s : scenes_)
			if (s.first == *tpl)
				next = s.second;
	if (next != shown_)
		show(next);
	fitCameras();
}

void VerticalCanvas::shutdown()
{
	if (mode_ == Mode::None)
		return;
	clearScenes();
#if BLUFOX_HAVE_CANVAS_API
	if (canvas_) {
		obs_canvas_remove(static_cast<obs_canvas_t *>(canvas_));
		obs_canvas_release(static_cast<obs_canvas_t *>(canvas_));
		canvas_ = nullptr;
	}
#endif
#if BLUFOX_HAVE_VIEW_VIDEO
	if (view_) {
		obs_view_remove(view_);
		obs_view_destroy(view_);
	}
#endif
	view_ = nullptr;
	viewVideo_ = nullptr;
	mode_ = Mode::None;
	appliedVersion_ = 0;
}

} // namespace blufox
