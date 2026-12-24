// SPDX-License-Identifier: GPL-2.0-or-later
#include "obs_control.hpp"
#include "scene_sync.hpp"

#include <obs-frontend-api.h>
#include <obs.hpp>
#include <util/dstr.h>
#include <util/platform.h>

#include <cstring>

namespace blufox {

namespace obsctl {

namespace {

constexpr const char *kSourceRole = "blufox.role"; // set by "Build my scenes": "camera", "overlay:<id>"

QString name(obs_source_t *source)
{
	return source ? QString::fromUtf8(obs_source_get_name(source)) : QString();
}

obs_source_t *sceneByName(const QString &n)
{
	obs_source_t *s = obs_get_source_by_name(n.toUtf8().constData());
	if (s && !obs_source_is_scene(s)) {
		obs_source_release(s);
		return nullptr;
	}
	return s;
}

bool idIs(const char *id, std::initializer_list<const char *> ids)
{
	if (!id)
		return false;
	for (const char *candidate : ids)
		if (std::strcmp(id, candidate) == 0)
			return true;
	return false;
}

bool isCamera(const char *id)
{
	return idIs(id, {"dshow_input", "av_capture_input", "av_capture_input_v2", "macos-avcapture",
			 "macos-avcapture-fast", "v4l2_input"});
}

bool isMic(const char *id)
{
	return idIs(id, {"wasapi_input_capture", "coreaudio_input_capture", "pulse_input_capture", "alsa_input_capture",
			 "jack_input_client"});
}

bool isCapture(const char *id)
{
	return idIs(id, {"game_capture", "window_capture", "monitor_capture", "xshm_input", "xcomposite_input",
			 "pipewire-desktop-capture-source", "pipewire-window-capture-source",
			 "pipewire-screen-capture-source", "screen_capture", "display_capture"});
}

QString overlayKindOf(obs_source_t *source)
{
	OBSDataAutoRelease d = obs_source_get_private_settings(source);
	const QString role = d ? QString::fromUtf8(obs_data_get_string(d, kSourceRole)) : QString();
	if (!role.startsWith(QStringLiteral("overlay:")))
		return QString();
	const QString id = role.mid(8);
	SceneSync &sync = SceneSync::instance();
	if (sync.hasLayout())
		for (const LayoutOverlay &o : sync.layout().overlays)
			if (o.id == id)
				return QString::fromLatin1(overlayKindId(o.kind));
	return QStringLiteral("overlay");
}

QString iconFor(obs_source_t *source, const QString &overlayKind)
{
	if (overlayKind == QLatin1String("alerts"))
		return QStringLiteral("bell");
	if (overlayKind == QLatin1String("goal"))
		return QStringLiteral("target");
	if (overlayKind == QLatin1String("chat"))
		return QStringLiteral("chat");
	if (overlayKind == QLatin1String("events"))
		return QStringLiteral("ticker");
	if (overlayKind == QLatin1String("leaderboard"))
		return QStringLiteral("trophy");
	const char *id = obs_source_get_unversioned_id(source);
	if (isCamera(id))
		return QStringLiteral("video");
	if (isMic(id))
		return QStringLiteral("mic");
	if (isCapture(id))
		return QStringLiteral("game");
	if (idIs(id, {"browser_source"}))
		return QStringLiteral("globe");
	if (idIs(id, {"text_gdiplus", "text_ft2_source", "text_ft2_source_v2"}))
		return QStringLiteral("title");
	if (idIs(id, {"image_source", "slideshow", "ffmpeg_source", "vlc_source"}))
		return QStringLiteral("film");
	if (idIs(id, {"scene", "group"}))
		return QStringLiteral("layers");
	if (idIs(id, {"wasapi_output_capture", "coreaudio_output_capture", "pulse_output_capture"}))
		return QStringLiteral("volume");
	return QStringLiteral("layers");
}

struct ItemList {
	QVector<SceneItemInfo> items;
};

bool collectItem(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
	auto *list = static_cast<ItemList *>(param);
	obs_source_t *source = obs_sceneitem_get_source(item);
	SceneItemInfo info;
	info.id = obs_sceneitem_get_id(item);
	info.name = name(source);
	info.overlayKindId = overlayKindOf(source);
	info.icon = iconFor(source, info.overlayKindId);
	info.visible = obs_sceneitem_visible(item);
	list->items.prepend(info); // OBS lists the top item first
	return true;
}

obs_source_t *micChannel()
{
	// OBS's audio channels: 1-2 Desktop Audio, 3-5 Mic/Aux.
	for (uint32_t ch = 3; ch <= 5; ++ch) {
		obs_source_t *s = obs_get_output_source(ch);
		if (s)
			return s;
	}
	return nullptr;
}

} // namespace

QStringList sceneNames()
{
	QStringList names;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; ++i)
		names << name(list.sources.array[i]);
	obs_frontend_source_list_free(&list);
	return names;
}

QString programScene()
{
	OBSSourceAutoRelease s = obs_frontend_get_current_scene();
	return name(s);
}

QString previewScene()
{
	if (!obs_frontend_preview_program_mode_active())
		return QString();
	OBSSourceAutoRelease s = obs_frontend_get_current_preview_scene();
	return name(s);
}

void setProgramScene(const QString &n)
{
	OBSSourceAutoRelease s = sceneByName(n);
	if (s)
		obs_frontend_set_current_scene(s);
}

void setPreviewScene(const QString &n)
{
	OBSSourceAutoRelease s = sceneByName(n);
	if (s && obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(s);
}

QString findScene(const QStringList &candidates)
{
	const QStringList names = sceneNames();
	for (const QString &c : candidates)
		for (const QString &n : names)
			if (n.compare(c, Qt::CaseInsensitive) == 0)
				return n;
	return QString();
}

bool studioMode()
{
	return obs_frontend_preview_program_mode_active();
}

void setStudioMode(bool on)
{
	if (studioMode() != on)
		obs_frontend_set_preview_program_mode(on);
}

void transitionToProgram()
{
	if (studioMode())
		obs_frontend_preview_program_trigger_transition();
}

QVector<TransitionInfo> transitions()
{
	QVector<TransitionInfo> out;
	obs_frontend_source_list list = {};
	obs_frontend_get_transitions(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *t = list.sources.array[i];
		out.push_back({name(t), obs_transition_fixed(t)});
	}
	obs_frontend_source_list_free(&list);
	return out;
}

QString currentTransition()
{
	OBSSourceAutoRelease t = obs_frontend_get_current_transition();
	return name(t);
}

void setTransition(const QString &n)
{
	obs_frontend_source_list list = {};
	obs_frontend_get_transitions(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		if (name(list.sources.array[i]) == n) {
			obs_frontend_set_current_transition(list.sources.array[i]);
			break;
		}
	}
	obs_frontend_source_list_free(&list);
}

int transitionMs()
{
	return obs_frontend_get_transition_duration();
}

void setTransitionMs(int ms)
{
	obs_frontend_set_transition_duration(qBound(50, ms, 20000));
}

QVector<SceneItemInfo> sceneItems(const QString &scene)
{
	ItemList list;
	OBSSourceAutoRelease s = sceneByName(scene);
	if (!s)
		return list.items;
	obs_scene_enum_items(obs_scene_from_source(s), collectItem, &list);
	return list.items;
}

void setItemVisible(const QString &scene, int64_t id, bool visible)
{
	OBSSourceAutoRelease s = sceneByName(scene);
	if (!s)
		return;
	if (obs_sceneitem_t *item = obs_scene_find_sceneitem_by_id(obs_scene_from_source(s), id))
		obs_sceneitem_set_visible(item, visible);
}

bool setChatOverlaysVisible(bool visible, bool *wasVisible)
{
	const QString scene = programScene();
	bool found = false;
	bool anyVisible = false;
	for (const SceneItemInfo &i : sceneItems(scene)) {
		if (i.overlayKindId != QLatin1String("chat"))
			continue;
		found = true;
		anyVisible = anyVisible || i.visible;
		setItemVisible(scene, i.id, visible);
	}
	if (wasVisible)
		*wasVisible = anyVisible;
	return found;
}

QImage sceneImage(const QString &scene, int width, int height)
{
	OBSSourceAutoRelease s = obs_get_source_by_name(scene.toUtf8().constData());
	if (!s || width <= 0 || height <= 0)
		return QImage();
	const uint32_t sw = obs_source_get_width(s);
	const uint32_t sh = obs_source_get_height(s);
	if (sw == 0 || sh == 0)
		return QImage();
	const auto w = static_cast<uint32_t>(width);
	const auto h = static_cast<uint32_t>(height);
	QImage out;
	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_stagesurf_t *stage = gs_stagesurface_create(w, h, GS_RGBA);
	if (tr && stage && gs_texrender_begin(tr, w, h)) {
		vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
		gs_ortho(0.0f, float(sw), 0.0f, float(sh), -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_source_video_render(s);
		gs_blend_state_pop();
		gs_texrender_end(tr);
		gs_stage_texture(stage, gs_texrender_get_texture(tr));
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		if (gs_stagesurface_map(stage, &data, &linesize)) {
			out = QImage(data, width, height, int(linesize), QImage::Format_RGBA8888).copy();
			gs_stagesurface_unmap(stage);
		}
	}
	if (stage)
		gs_stagesurface_destroy(stage);
	if (tr)
		gs_texrender_destroy(tr);
	obs_leave_graphics();
	// The scene's own alpha would make empty parts see-through: show them black.
	if (!out.isNull())
		out = out.convertToFormat(QImage::Format_RGB32);
	return out;
}

bool recording()
{
	return obs_frontend_recording_active();
}

bool recordingPaused()
{
	return obs_frontend_recording_active() && obs_frontend_recording_paused();
}

void startRecording()
{
	if (!obs_frontend_recording_active())
		obs_frontend_recording_start();
}

void stopRecording()
{
	if (obs_frontend_recording_active())
		obs_frontend_recording_stop();
}

QString recordingFolder()
{
	char *path = obs_frontend_get_current_record_output_path();
	const QString out = path ? QString::fromUtf8(path) : QString();
	bfree(path);
	return out;
}

quint64 recordingBytes()
{
	OBSOutputAutoRelease out = obs_frontend_get_recording_output();
	return out && obs_output_active(out) ? obs_output_get_total_bytes(out) : 0;
}

bool replayBufferActive()
{
	return obs_frontend_replay_buffer_active();
}

void startReplayBuffer()
{
	if (!obs_frontend_replay_buffer_active())
		obs_frontend_replay_buffer_start();
}

void stopReplayBuffer()
{
	if (obs_frontend_replay_buffer_active())
		obs_frontend_replay_buffer_stop();
}

void saveReplay()
{
	if (obs_frontend_replay_buffer_active())
		obs_frontend_replay_buffer_save();
}

int replayBufferSeconds()
{
	OBSOutputAutoRelease out = obs_frontend_get_replay_buffer_output();
	if (!out)
		return 0;
	OBSDataAutoRelease s = obs_output_get_settings(out);
	return s ? int(obs_data_get_int(s, "max_time_sec")) : 0;
}

QString lastReplay()
{
	char *path = obs_frontend_get_last_replay();
	const QString out = path ? QString::fromUtf8(path) : QString();
	bfree(path);
	return out;
}

bool micMuted(bool *exists)
{
	OBSSourceAutoRelease mic = micChannel();
	if (exists)
		*exists = mic != nullptr;
	return mic && obs_source_muted(mic);
}

void setMicMuted(bool muted)
{
	OBSSourceAutoRelease mic = micChannel();
	if (mic)
		obs_source_set_muted(mic, muted);
}

QVector<AudioInfo> audioSources()
{
	QVector<AudioInfo> out;
	QStringList seen;
	auto add = [&](obs_source_t *s, const QString &icon) {
		if (!s || !(obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO))
			return;
		const QString n = name(s);
		if (n.isEmpty() || seen.contains(n))
			return;
		seen << n;
		out.push_back({n, icon, obs_source_muted(s)});
	};
	for (uint32_t ch = 1; ch <= 6; ++ch) {
		OBSSourceAutoRelease s = obs_get_output_source(ch);
		add(s, ch <= 2 ? QStringLiteral("monitor") : QStringLiteral("mic"));
	}
	const QString scene = programScene();
	OBSSourceAutoRelease sceneSource = sceneByName(scene);
	if (sceneSource) {
		struct Ctx {
			std::function<void(obs_source_t *, const QString &)> add;
		} ctx{[&](obs_source_t *s, const QString &icon) {
			add(s, icon);
		}};
		obs_scene_enum_items(
			obs_scene_from_source(sceneSource),
			[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
				auto *c = static_cast<Ctx *>(param);
				obs_source_t *s = obs_sceneitem_get_source(item);
				const QString kind = overlayKindOf(s);
				c->add(s, kind == QLatin1String("alerts") ? QStringLiteral("bell") : iconFor(s, kind));
				return true;
			},
			&ctx);
	}
	return out;
}

obs_source_t *audioSourceByName(const QString &n)
{
	return obs_get_source_by_name(n.toUtf8().constData());
}

void setMuted(const QString &n, bool muted)
{
	OBSSourceAutoRelease s = obs_get_source_by_name(n.toUtf8().constData());
	if (s)
		obs_source_set_muted(s, muted);
}

namespace {

QStringList sourcesWhere(bool (*test)(const char *))
{
	struct Ctx {
		bool (*test)(const char *);
		QStringList names;
	} ctx{test, {}};
	obs_enum_sources(
		[](void *param, obs_source_t *s) {
			auto *c = static_cast<Ctx *>(param);
			if (c->test(obs_source_get_unversioned_id(s)) && obs_source_active(s))
				c->names << name(s);
			return true;
		},
		&ctx);
	// Mic/Aux is an output channel, not part of obs_enum_sources.
	return ctx.names;
}

} // namespace

QStringList micSources()
{
	QStringList out = sourcesWhere(isMic);
	OBSSourceAutoRelease mic = micChannel();
	if (mic && !out.contains(name(mic)))
		out.prepend(name(mic));
	return out;
}

QStringList cameraSources()
{
	return sourcesWhere(isCamera);
}

double cpuPercent()
{
	static os_cpu_usage_info_t *info = os_cpu_usage_info_start();
	static int readings = 0;
	if (!info)
		return -1.0;
	const double v = os_cpu_usage_info_query(info);
	return ++readings < 2 ? -1.0 : v;
}

QString hotkeyText(obs_hotkey_id id)
{
	struct Ctx {
		obs_hotkey_id id;
		QString text;
	} ctx{id, {}};
	obs_enum_hotkey_bindings(
		[](void *param, size_t, obs_hotkey_binding_t *binding) {
			auto *c = static_cast<Ctx *>(param);
			if (obs_hotkey_binding_get_hotkey_id(binding) != c->id)
				return true;
			const obs_key_combination_t combo = obs_hotkey_binding_get_key_combination(binding);
			if (obs_key_combination_is_empty(combo))
				return true;
			dstr s = {};
			obs_key_combination_to_str(combo, &s);
			c->text = QString::fromUtf8(s.array ? s.array : "");
			dstr_free(&s);
			return c->text.isEmpty();
		},
		&ctx);
	return ctx.text;
}

} // namespace obsctl

} // namespace blufox
