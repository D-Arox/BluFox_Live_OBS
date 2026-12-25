// SPDX-License-Identifier: GPL-2.0-or-later
#include "obs_scenes.hpp"

#include "../core/scene_ownership.hpp"
#include "../core/scene_transform.hpp"
#include "../ui/i18n.hpp"

#include <obs-frontend-api.h>
#include <obs.hpp>
#include <plugin-support.h>

#include <QFileInfo>

#include <algorithm>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace blufox {

namespace {

// Private settings the builder writes (inside OBS's scene collection only).
constexpr const char *kItemKey = "blufox.key";                // scene item: the plan's part key
constexpr const char *kItemTransform = "blufox.t";            // scene item: the transform it set
constexpr const char *kSceneTemplate = "blufox.template";     // scene: the template id
constexpr const char *kSceneMade = "blufox.made";             // scene: keys of items it made
constexpr const char *kSourceRole = "blufox.role";            // source: what it is ("camera", "overlay:<id>@<scene>")
constexpr const char *kSceneTransition = "blufox.transition"; // scene: the transition override it set ("<name>|<ms>")

// scene_transform.hpp speaks OBS's numbers without OBS's headers
static_assert(kObsAlignLeft == OBS_ALIGN_LEFT && kObsAlignTop == OBS_ALIGN_TOP && kObsAlignCenter == OBS_ALIGN_CENTER &&
		      kObsAlignRight == OBS_ALIGN_RIGHT && kObsAlignBottom == OBS_ALIGN_BOTTOM,
	      "OBS alignment flags");
static_assert(kObsBoundsStretch == OBS_BOUNDS_STRETCH && kObsBoundsScaleInner == OBS_BOUNDS_SCALE_INNER &&
		      kObsBoundsMaxOnly == OBS_BOUNDS_MAX_ONLY,
	      "OBS bounds types");

constexpr const char *kBrowserId = "browser_source";

struct PlatformIds {
	std::vector<const char *> camera;
	const char *cameraProp;
	std::vector<const char *> mic;
	const char *micProp;
	std::vector<const char *> desktop;
	std::vector<const char *> game;
	std::vector<const char *> screen;
	std::vector<const char *> text;
	std::vector<const char *> color;
};

const PlatformIds &ids()
{
#if defined(_WIN32)
	static const PlatformIds p{{"dshow_input"},
				   "video_device_id",
				   {"wasapi_input_capture"},
				   "device_id",
				   {"wasapi_output_capture"},
				   {"game_capture"},
				   {"monitor_capture"},
				   {"text_gdiplus_v3", "text_gdiplus_v2", "text_gdiplus"},
				   {"color_source_v3", "color_source_v2", "color_source"}};
#elif defined(__APPLE__)
	static const PlatformIds p{{"macos-avcapture", "av_capture_input_v2", "av_capture_input"},
				   "device",
				   {"coreaudio_input_capture"},
				   "device_id",
				   {},
				   {},
				   {"screen_capture", "display_capture"},
				   {"text_ft2_source_v2", "text_ft2_source"},
				   {"color_source_v3", "color_source_v2", "color_source"}};
#else
	static const PlatformIds p{{"v4l2_input"},
				   "device_id",
				   {"pulse_input_capture"},
				   "device_id",
				   {"pulse_output_capture"},
				   {},
				   {"pipewire-screen-capture-source", "pipewire-desktop-capture-source",
				    "xshm_input_v2", "xshm_input"},
				   {"text_ft2_source_v2", "text_ft2_source"},
				   {"color_source_v3", "color_source_v2", "color_source"}};
#endif
	return p;
}

bool hasInputType(const char *id)
{
	const char *type = nullptr;
	for (size_t i = 0; obs_enum_input_types(i, &type); ++i)
		if (type && std::strcmp(type, id) == 0)
			return true;
	return false;
}

const char *firstInput(const std::vector<const char *> &candidates)
{
	for (const char *id : candidates)
		if (hasInputType(id))
			return id;
	return nullptr;
}

QVector<DeviceItem> listProperty(const char *sourceId, const char *prop, int max = 64)
{
	QVector<DeviceItem> out;
	if (!sourceId)
		return out;
	// A short-lived private source, never shown and with no device picked:
	// several sources' property lists need their own data (Video4Linux's
	// crashes on obs_get_source_properties' null), as in OBS's own dialogs.
	OBSDataAutoRelease settings = obs_data_create();
	obs_source_t *probe = obs_source_create_private(sourceId, "BluFox device list", settings);
	if (!probe)
		return out;
	obs_properties_t *props = obs_source_properties(probe);
	if (!props) {
		obs_source_release(probe);
		return out;
	}
	obs_property_t *p = obs_properties_get(props, prop);
	if (p && obs_property_get_type(p) == OBS_PROPERTY_LIST &&
	    obs_property_list_format(p) == OBS_COMBO_FORMAT_STRING) {
		const size_t n = obs_property_list_item_count(p);
		for (size_t i = 0; i < n && out.size() < max; ++i) {
			if (obs_property_list_item_disabled(p, i))
				continue;
			const char *name = obs_property_list_item_name(p, i);
			const char *value = obs_property_list_item_string(p, i);
			if (!name || !value || !*value)
				continue;
			out.push_back({QString::fromUtf8(name).trimmed().left(120), QString::fromUtf8(value)});
		}
	}
	obs_properties_destroy(props);
	obs_source_release(probe);
	return out;
}

QString overlayKindKey(OverlayKind k)
{
	return QStringLiteral("Scenes.Part.%1").arg(QString::fromLatin1(overlayKindId(k)));
}

bool sourceExists(const QString &name)
{
	obs_source_t *s = obs_get_source_by_name(name.toUtf8().constData());
	if (!s)
		return false;
	obs_source_release(s);
	return true;
}

// A source name nobody uses yet in this collection.
QString freeName(const QString &base)
{
	if (!sourceExists(base))
		return base;
	for (int n = 2; n < 1000; ++n) {
		const QString candidate = QStringLiteral("%1 %2").arg(base).arg(n);
		if (!sourceExists(candidate))
			return candidate;
	}
	return base;
}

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

QString itemString(obs_sceneitem_t *item, const char *key)
{
	OBSDataAutoRelease d = obs_sceneitem_get_private_settings(item);
	return d ? QString::fromUtf8(obs_data_get_string(d, key)) : QString();
}

ItemTransform readTransform(obs_sceneitem_t *item)
{
	ItemTransform t;
	vec2 v;
	obs_sceneitem_get_pos(item, &v);
	t.posX = v.x;
	t.posY = v.y;
	t.rot = obs_sceneitem_get_rot(item);
	obs_sceneitem_get_scale(item, &v);
	t.scaleX = v.x;
	t.scaleY = v.y;
	t.alignment = obs_sceneitem_get_alignment(item);
	t.boundsType = int(obs_sceneitem_get_bounds_type(item));
	t.boundsAlignment = obs_sceneitem_get_bounds_alignment(item);
	obs_sceneitem_get_bounds(item, &v);
	t.boundsX = v.x;
	t.boundsY = v.y;
	obs_sceneitem_crop crop;
	obs_sceneitem_get_crop(item, &crop);
	t.cropLeft = crop.left;
	t.cropTop = crop.top;
	t.cropRight = crop.right;
	t.cropBottom = crop.bottom;
	return t;
}

void applyTransform(obs_sceneitem_t *item, const ItemTransform &t)
{
	obs_sceneitem_defer_update_begin(item);
	vec2 v;
	obs_sceneitem_set_alignment(item, t.alignment);
	v.x = t.posX;
	v.y = t.posY;
	obs_sceneitem_set_pos(item, &v);
	obs_sceneitem_set_rot(item, t.rot);
	v.x = t.scaleX;
	v.y = t.scaleY;
	obs_sceneitem_set_scale(item, &v);
	obs_sceneitem_set_bounds_type(item, obs_bounds_type(t.boundsType));
	obs_sceneitem_set_bounds_alignment(item, t.boundsAlignment);
	v.x = t.boundsX;
	v.y = t.boundsY;
	obs_sceneitem_set_bounds(item, &v);
	obs_sceneitem_crop crop{t.cropLeft, t.cropTop, t.cropRight, t.cropBottom};
	obs_sceneitem_set_crop(item, &crop);
	obs_sceneitem_defer_update_end(item);
}

// Sets the transform and remembers it (what OBS reports back, so its own
// rounding is part of the record).
void setOwnedTransform(obs_sceneitem_t *item, const std::string &key, const ItemTransform &t)
{
	applyTransform(item, t);
	OBSDataAutoRelease d = obs_sceneitem_get_private_settings(item);
	if (!d)
		return;
	obs_data_set_string(d, kItemKey, key.c_str());
	obs_data_set_string(d, kItemTransform, encodeTransform(readTransform(item)).c_str());
}

// Where the builder puts a part (scene_transform.hpp). 'src': the item's
// source, whose size a camera box crops to.
ItemTransform targetTransform(const PlannedPart &part, uint32_t cw, uint32_t ch, obs_source_t *src = nullptr)
{
	const double sw = src ? double(obs_source_get_width(src)) : 0.0;
	const double sh = src ? double(obs_source_get_height(src)) : 0.0;
	return partTransform(part, double(cw), double(ch), sw, sh);
}

// 0xRRGGBB -> OBS's 0xAABBGGRR
long long obsColor(uint32_t rgb)
{
	const uint32_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
	return (long long)(0xff000000u | (b << 16) | (g << 8) | r);
}

void textSettings(obs_data_t *s, const char *id, const QString &text, int size, uint32_t rgb)
{
	obs_data_set_string(s, "text", text.toUtf8().constData());
	OBSDataAutoRelease font = obs_data_create();
#if defined(_WIN32)
	obs_data_set_string(font, "face", "Segoe UI");
	obs_data_set_string(font, "style", "Bold");
#elif defined(__APPLE__)
	obs_data_set_string(font, "face", "Helvetica Neue");
	obs_data_set_string(font, "style", "Bold");
#else
	obs_data_set_string(font, "face", "Sans Serif");
	obs_data_set_string(font, "style", "Bold");
#endif
	obs_data_set_int(font, "size", size);
	obs_data_set_int(font, "flags", 1); // bold
	obs_data_set_obj(s, "font", font);
	if (std::strncmp(id, "text_gdiplus", 12) == 0) {
		// GDI+ text: colour as 0xBBGGRR, centred
		obs_data_set_int(s, "color", obsColor(rgb) & 0xffffff);
		obs_data_set_int(s, "opacity", 100);
		obs_data_set_string(s, "align", "center");
		obs_data_set_string(s, "valign", "center");
	} else {
		obs_data_set_int(s, "color1", obsColor(rgb));
		obs_data_set_int(s, "color2", obsColor(rgb));
	}
}

struct SceneItems {
	std::map<std::string, obs_sceneitem_t *> byKey; // weak, valid while the scene lives
};

SceneItems itemsOf(obs_scene_t *scene)
{
	SceneItems out;
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			auto *o = static_cast<SceneItems *>(param);
			const QString key = itemString(item, kItemKey);
			if (!key.isEmpty())
				o->byKey.emplace(key.toStdString(), item);
			return true;
		},
		&out);
	return out;
}

// Every scene of the current collection made by the builder, with its template.
std::vector<std::pair<obs_source_t *, SceneTemplate>> builderScenes(obs_frontend_source_list &list)
{
	std::vector<std::pair<obs_source_t *, SceneTemplate>> out;
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *s = list.sources.array[i];
		const auto tpl = parseTemplateId(privateString(s, kSceneTemplate).toStdString());
		if (tpl)
			out.emplace_back(s, *tpl);
	}
	return out;
}

// A source the builder made in this collection, by role.
obs_source_t *findRole(const QString &role)
{
	struct Find {
		QString role;
		obs_source_t *found = nullptr;
	} f{role, nullptr};
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto *ff = static_cast<Find *>(param);
			if (privateString(source, kSourceRole) == ff->role) {
				ff->found = obs_source_get_ref(source);
				return false;
			}
			return true;
		},
		&f);
	return f.found; // a new reference, or null
}

void canvasSize(uint32_t &w, uint32_t &h);

// A BluFox page (overlay, layers, screen) as a browser source: exactly the
// canvas's size (the page draws its 1920 x 1080 picture at that size, sharp,
// so OBS never scales it up), at the canvas's frame rate, kept running while
// hidden (no reload on a scene switch, which would show it without its fonts
// again), and with OBS's see-through page style.
void browserPageSettings(obs_data_t *st, const QString &url, uint32_t w, uint32_t h, bool rerouteAudio)
{
	obs_data_set_string(st, "url", url.toUtf8().constData());
	obs_data_set_int(st, "width", int(w));
	obs_data_set_int(st, "height", int(h));
	obs_data_set_bool(st, "fps_custom", false);
	obs_data_set_bool(st, "shutdown", false);
	obs_data_set_bool(st, "restart_when_active", false);
	obs_data_set_string(st, "css",
			    "body { background-color: rgba(0, 0, 0, 0); margin: 0px auto; overflow: hidden; }");
	// alert and layer sounds in OBS's mixer, so they are on the stream and have a fader
	obs_data_set_bool(st, "reroute_audio", rerouteAudio);
}

bool isPage(PartRole r)
{
	return r == PartRole::Overlay || r == PartRole::Layers || r == PartRole::Screen;
}

QString roleOf(const PlannedPart &part, SceneTemplate tpl)
{
	switch (part.role) {
	case PartRole::Background:
		return QStringLiteral("background:%1").arg(part.color, 6, 16, QLatin1Char('0'));
	case PartRole::Title:
	case PartRole::Subtitle:
		return QStringLiteral("text:%1:%2")
			.arg(QString::fromLatin1(templateId(tpl)), QString::fromStdString(part.key));
	case PartRole::Game:
		return QStringLiteral("game");
	case PartRole::Camera:
		return QStringLiteral("camera");
	case PartRole::Overlay:
		// one page per scene: its link draws the box where that scene puts it
		if (!part.sceneId.empty())
			return QStringLiteral("overlay:%1@%2")
				.arg(QString::fromStdString(part.overlayId), QString::fromStdString(part.sceneId));
		return QStringLiteral("overlay:%1").arg(QString::fromStdString(part.overlayId));
	case PartRole::Layers:
		return QStringLiteral("layers@%1").arg(QString::fromStdString(part.sceneId));
	case PartRole::Screen:
		return QStringLiteral("screen@%1").arg(QString::fromStdString(part.sceneId));
	}
	return QString();
}

// The link a page part shows: its scene's page (with ?scene=), the layers
// page, or the overlay's plain link. Empty: none (the part is left out).
QString pageUrl(const PlannedPart &part, const Layout &layout)
{
	if (part.role == PartRole::Layers || part.role == PartRole::Screen) {
		for (const LayoutScene &s : layout.scenes)
			if (s.id.toStdString() == part.sceneId)
				return part.role == PartRole::Layers ? s.layersUrl : s.screenUrl;
		return QString();
	}
	if (part.role != PartRole::Overlay)
		return QString();
	if (!part.sceneId.empty())
		return sceneItemUrl(layout, QString::fromStdString(part.sceneId),
				    QString::fromStdString(part.overlayId));
	const LayoutOverlay *o = findOverlay(layout, QString::fromStdString(part.overlayId));
	return o ? o->url : QString();
}

// What a page part is called in OBS's source list: "BluFox Chat · Gameplay".
QString pageName(const PlannedPart &part, const Layout &layout)
{
	QString scene;
	for (const LayoutScene &s : layout.scenes)
		if (s.id.toStdString() == part.sceneId) {
			const auto tpl = parseTemplateId(s.templateId.toStdString());
			scene = tpl ? T(QString::fromStdString(templateNameKey(*tpl))) : s.name;
		}
	if (part.role == PartRole::Layers)
		return T("Scenes.Source.Layers").arg(scene);
	if (part.role == PartRole::Screen)
		return T("Scenes.Source.ScreenPage").arg(scene);
	const LayoutOverlay *o = findOverlay(layout, QString::fromStdString(part.overlayId));
	const QString what = part.overlay == OverlayKind::Other && o && !o->name.isEmpty()
				     ? o->name
				     : T(overlayKindKey(part.overlay));
	const QString name = T("Scenes.Source.Overlay").arg(what);
	return scene.isEmpty() ? name : T("Scenes.Source.In").arg(name, scene);
}

// The browser source of a page part: the builder's one with this role (its
// link brought up to date), or a new one when 'create'. A new reference, or null.
obs_source_t *pageSource(const PlannedPart &part, const Layout &layout, bool create, bool *made = nullptr)
{
	const QString url = pageUrl(part, layout);
	const QString role = roleOf(part, SceneTemplate::Gameplay);
	uint32_t cw = 1920, ch = 1080;
	canvasSize(cw, ch);
	if (obs_source_t *existing = findRole(role)) {
		OBSDataAutoRelease cur = obs_source_get_settings(existing);
		OBSDataAutoRelease st = obs_data_create();
		bool changed = false;
		if (!url.isEmpty() && QString::fromUtf8(obs_data_get_string(cur, "url")) != url) {
			obs_data_set_string(st, "url", url.toUtf8().constData());
			changed = true;
		}
		// an earlier build's 1920 x 1080 page on a bigger (or smaller) canvas: made the canvas's size
		if (obs_data_get_int(cur, "width") != int(cw) || obs_data_get_int(cur, "height") != int(ch)) {
			obs_data_set_int(st, "width", int(cw));
			obs_data_set_int(st, "height", int(ch));
			changed = true;
		}
		if (obs_data_get_bool(cur, "shutdown") || obs_data_get_bool(cur, "fps_custom")) {
			obs_data_set_bool(st, "shutdown", false);
			obs_data_set_bool(st, "fps_custom", false);
			changed = true;
		}
		if (changed)
			obs_source_update(existing, st);
		return existing;
	}
	if (!create || url.isEmpty() || !hasInputType(kBrowserId))
		return nullptr;
	OBSDataAutoRelease st = obs_data_create();
	browserPageSettings(st, url, cw, ch,
			    part.role == PartRole::Layers ||
				    (part.role == PartRole::Overlay && part.overlay == OverlayKind::Alerts));
	obs_source_t *src =
		obs_source_create(kBrowserId, freeName(pageName(part, layout)).toUtf8().constData(), st, nullptr);
	if (!src)
		return nullptr;
	setPrivateString(src, kSourceRole, role);
	if (made)
		*made = true;
	return src;
}

// A scene's transition override (OBS's own: the scene's "transition" and
// "transition_duration"), set to BluFox's unless the streamer set their own
// in OBS since. Returns true when it is (or would be) changed.
bool sceneTransition(obs_source_t *scene, const LayoutScene *ls, bool dryRun)
{
	if (!ls || ls->transitionKind.isEmpty())
		return false;
	const char *wantedId = ls->transitionKind == QLatin1String("fade") ? "fade_transition" : "cut_transition";
	QString name;
	obs_frontend_source_list transitions = {};
	obs_frontend_get_transitions(&transitions);
	for (size_t i = 0; i < transitions.sources.num; ++i) {
		obs_source_t *t = transitions.sources.array[i];
		if (std::strcmp(obs_source_get_unversioned_id(t), wantedId) == 0) {
			name = QString::fromUtf8(obs_source_get_name(t));
			break;
		}
	}
	obs_frontend_source_list_free(&transitions);
	if (name.isEmpty())
		return false;
	const int ms = ls->transitionKind == QLatin1String("fade") ? ls->transitionMs : 0;
	OBSDataAutoRelease d = obs_source_get_private_settings(scene);
	if (!d)
		return false;
	const QString current = QString::fromUtf8(obs_data_get_string(d, "transition"));
	const QString record = QStringLiteral("%1|%2").arg(current).arg(obs_data_get_int(d, "transition_duration"));
	const QString mine = QString::fromUtf8(obs_data_get_string(d, kSceneTransition));
	// the streamer's own override (one the builder did not set) stays
	if (!current.isEmpty() && record != mine)
		return false;
	const QString want = QStringLiteral("%1|%2").arg(name).arg(ms);
	if (record == want && current == name)
		return false;
	if (!dryRun) {
		obs_data_set_string(d, "transition", name.toUtf8().constData());
		obs_data_set_int(d, "transition_duration", ms);
		obs_data_set_string(d, kSceneTransition, want.toUtf8().constData());
	}
	return true;
}

// Is this item key a part the builder may take out when no plan has it?
// The builder's items it takes out when the plan no longer has them. The
// background and texts go when BluFox draws Starting soon / BRB / Ending itself.
bool removableKey(const std::string &key)
{
	return key.rfind("overlay:", 0) == 0 || key == "layers" || key == "screen" || key.rfind("camera:", 0) == 0 ||
	       key == "background" || key == "title" || key == "subtitle";
}

// The overlay kind an item key stands for in the report ("overlay:chat" from
// older builds, "overlay:<id>" now), or nothing (layers, cameras).
std::optional<OverlayKind> keyKind(const std::string &key, const Layout &layout)
{
	if (key.rfind("overlay:", 0) != 0)
		return std::nullopt;
	const std::string rest = key.substr(8);
	if (const auto k = parseOverlayKind(rest))
		return k;
	if (const LayoutOverlay *o = findOverlay(layout, QString::fromStdString(rest)))
		return o->kind;
	return OverlayKind::Other;
}

QStringList sceneMade(obs_source_t *scene)
{
	QStringList out;
	for (const std::string &k : splitKeys(privateString(scene, kSceneMade).toStdString()))
		out << QString::fromStdString(k);
	return out;
}

void setSceneMade(obs_source_t *scene, const QStringList &keys)
{
	std::vector<std::string> v;
	for (const QString &k : keys)
		v.push_back(k.toStdString());
	setPrivateString(scene, kSceneMade, QString::fromStdString(joinKeys(v)));
}

void canvasSize(uint32_t &w, uint32_t &h)
{
	obs_video_info ovi;
	if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
		w = ovi.base_width;
		h = ovi.base_height;
	}
}

} // namespace

// ---------------------------------------------------------------------------

DeviceLists listDevices()
{
	DeviceLists d;
	const PlatformIds &p = ids();
	const char *camera = firstInput(p.camera);
	const char *mic = firstInput(p.mic);
	d.cameraSupported = camera != nullptr;
	d.micSupported = mic != nullptr;
#if !defined(_WIN32) && !defined(__APPLE__)
	// Without Video4Linux on this system there is no camera to list, and
	// OBS's own v4l2 property list crashes then (it frees a buffer it never
	// set up when /sys/class/video4linux is missing), so it isn't asked.
	if (camera && std::strcmp(camera, "v4l2_input") == 0 &&
	    !QFileInfo::exists(QStringLiteral("/sys/class/video4linux")))
		camera = nullptr;
#endif
	d.cameras = listProperty(camera, p.cameraProp);
	d.mics = listProperty(mic, p.micProp);
	if (const char *game = firstInput(p.game)) {
		GameItem any;
		any.mode = GameMode::AnyFullscreen;
		any.name = T("Scenes.Game.Any");
		any.sub = T("Scenes.Game.Any.Sub");
		d.games.push_back(any);
		for (const DeviceItem &w : listProperty(game, "window", 20)) {
			GameItem item;
			item.mode = GameMode::Window;
			item.name = w.name;
			item.sub = T("Scenes.Game.Window.Sub");
			item.window = w.value;
			d.games.push_back(item);
		}
	} else {
		d.missing << QStringLiteral("Scenes.Missing.GameCapture");
	}
	if (firstInput(p.screen)) {
		GameItem screen;
		screen.mode = GameMode::Screen;
		screen.name = T("Scenes.Game.Screen");
		screen.sub = T("Scenes.Game.Screen.Sub");
		d.games.push_back(screen);
	}
	GameItem none;
	none.mode = GameMode::None;
	none.name = T("Scenes.Game.None");
	none.sub = T("Scenes.Game.None.Sub");
	d.games.push_back(none);
	if (!firstInput(p.desktop))
		d.missing << QStringLiteral("Scenes.Missing.DesktopAudio");
	if (!hasInputType(kBrowserId))
		d.missing << QStringLiteral("Scenes.Missing.Browser");
	return d;
}

PlanInput planInput(const BuildChoices &c, const Layout &layout)
{
	PlanInput in;
	in.templates = c.templates;
	in.camera = !c.camera.isEmpty() && firstInput(ids().camera) != nullptr;
	in.game = c.game.mode;
	if (in.game == GameMode::Screen && !firstInput(ids().screen))
		in.game = GameMode::None;
	if ((in.game == GameMode::AnyFullscreen || in.game == GameMode::Window) && !firstInput(ids().game))
		in.game = GameMode::None;
	if (hasInputType(kBrowserId))
		in.overlays = planOverlays(layout);
	// the scenes as BluFox's Studio arranged them
	for (const LayoutScene &s : layout.scenes)
		if (const auto sc = sceneLayoutIn(s))
			in.scenes.push_back(*sc);
	return in;
}

QStringList sceneCollections()
{
	QStringList out;
	char **names = obs_frontend_get_scene_collections();
	for (char **n = names; n && *n; ++n)
		out << QString::fromUtf8(*n);
	bfree(names);
	return out;
}

QString currentSceneCollection()
{
	char *name = obs_frontend_get_current_scene_collection();
	const QString out = QString::fromUtf8(name ? name : "");
	bfree(name);
	return out;
}

bool outputsActive()
{
	return obs_frontend_streaming_active() || obs_frontend_recording_active() ||
	       obs_frontend_replay_buffer_active();
}

QString newCollectionName(const QString &base)
{
	std::vector<std::string> taken;
	for (const QString &n : sceneCollections())
		taken.push_back(n.toStdString());
	return QString::fromStdString(uniqueName(base.toStdString(), taken));
}

// ---------------------------------------------------------------------------

SceneWriter::SceneWriter(const BuildChoices &choices, const Layout &layout, bool freshCollection)
	: choices_(choices),
	  layout_(layout),
	  fresh_(freshCollection)
{
	plan_ = planScenes(planInput(choices_, layout_));
	canvasSize(canvasW_, canvasH_);
	if (fresh_) {
		obs_frontend_source_list list = {};
		obs_frontend_get_scenes(&list);
		for (size_t i = 0; i < list.sources.num; ++i)
			defaultScenes_ << QString::fromUtf8(obs_source_get_name(list.sources.array[i]));
		obs_frontend_source_list_free(&list);
	}
}

SceneWriter::~SceneWriter()
{
	for (obs_source_t *s : made_)
		obs_source_release(s);
	for (obs_source_t *s : madeScenes_)
		obs_source_release(s);
}

QString SceneWriter::sceneName(int index) const
{
	if (index < 0 || index >= sceneCount())
		return QString();
	return T(QString::fromStdString(templateNameKey(plan_.scenes[size_t(index)].tpl)));
}

obs_source_t *SceneWriter::findOwnScene(SceneTemplate tpl)
{
	obs_frontend_source_list list = {};
	obs_source_t *found = nullptr;
	for (const auto &[scene, t] : builderScenes(list))
		if (t == tpl && !found)
			found = obs_source_get_ref(scene);
	obs_frontend_source_list_free(&list);
	return found;
}

obs_source_t *SceneWriter::sharedSource(const PlannedPart &part, SceneTemplate tpl)
{
	const QString role = roleOf(part, tpl);
	obs_source_t *existing = findRole(role);
	const PlatformIds &p = ids();
	if (existing) {
		// The builder's own camera and game follow what was picked now.
		OBSDataAutoRelease s = obs_data_create();
		bool update = false;
		if (part.role == PartRole::Camera && !choices_.camera.isEmpty()) {
			obs_data_set_string(s, p.cameraProp, choices_.camera.toUtf8().constData());
			update = true;
		}
		if (isPage(part.role)) {
			// brings its link (and its size) up to date
			obs_source_release(existing);
			return pageSource(part, layout_, false);
		}
		if (update)
			obs_source_update(existing, s);
		return existing;
	}

	const char *id = nullptr;
	QString name;
	OBSDataAutoRelease s = obs_data_create();
	switch (part.role) {
	case PartRole::Background:
		id = firstInput(p.color);
		name = T("Scenes.Source.Background");
		obs_data_set_int(s, "color", obsColor(part.color));
		obs_data_set_int(s, "width", canvasW_);
		obs_data_set_int(s, "height", canvasH_);
		break;
	case PartRole::Title:
	case PartRole::Subtitle: {
		id = firstInput(p.text);
		const QString scene = T(QString::fromStdString(templateNameKey(tpl)));
		name = T(part.role == PartRole::Title ? "Scenes.Source.Title" : "Scenes.Source.Subtitle").arg(scene);
		if (id)
			textSettings(s, id, T(QString::fromStdString(part.textKey)),
				     int(part.textSize * canvasH_ / 1080), part.color);
		break;
	}
	case PartRole::Game:
		switch (choices_.game.mode) {
		case GameMode::AnyFullscreen:
			id = firstInput(p.game);
			name = T("Scenes.Source.Game");
			obs_data_set_string(s, "capture_mode", "any_fullscreen");
			break;
		case GameMode::Window:
			id = firstInput(p.game);
			name = T("Scenes.Source.Game");
			obs_data_set_string(s, "capture_mode", "window");
			obs_data_set_string(s, "window", choices_.game.window.toUtf8().constData());
			break;
		case GameMode::Screen:
			id = firstInput(p.screen);
			name = T("Scenes.Source.Screen");
			break;
		case GameMode::None:
			break;
		}
		break;
	case PartRole::Camera:
		id = firstInput(p.camera);
		name = T("Scenes.Source.Camera");
		obs_data_set_string(s, p.cameraProp, choices_.camera.toUtf8().constData());
		break;
	case PartRole::Overlay:
	case PartRole::Layers:
	case PartRole::Screen: {
		bool made = false;
		obs_source_t *page = pageSource(part, layout_, true, &made);
		if (page && made)
			made_.push_back(obs_source_get_ref(page));
		return page;
	}
	}
	if (!id)
		return nullptr;
	obs_source_t *src = obs_source_create(id, freeName(name).toUtf8().constData(), s, nullptr);
	if (!src)
		return nullptr;
	setPrivateString(src, kSourceRole, role);
	made_.push_back(obs_source_get_ref(src));
	return src;
}

void SceneWriter::place(obs_sceneitem_t *item, const PlannedPart &part)
{
	setOwnedTransform(item, part.key, targetTransform(part, canvasW_, canvasH_, obs_sceneitem_get_source(item)));
	obs_sceneitem_set_visible(item, !part.hidden);
}

bool SceneWriter::writeScene(int index)
{
	if (index < 0 || index >= sceneCount())
		return false;
	const ScenePlan &sp = plan_.scenes[size_t(index)];
	obs_source_t *sceneSource = findOwnScene(sp.tpl);
	if (!sceneSource) {
		const QString name = freeName(T(QString::fromStdString(templateNameKey(sp.tpl))));
		obs_scene_t *scene = obs_scene_create(name.toUtf8().constData());
		if (!scene)
			return false;
		sceneSource = obs_source_get_ref(obs_scene_get_source(scene));
		obs_scene_release(scene);
		setPrivateString(sceneSource, kSceneTemplate, QString::fromLatin1(templateId(sp.tpl)));
		madeScenes_.push_back(obs_source_get_ref(sceneSource));
	}
	if (!firstScene_)
		firstScene_ = sceneSource;
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	QStringList made = sceneMade(sceneSource);
	SceneItems items = itemsOf(scene);
	for (const PlannedPart &part : sp.parts) {
		ItemState st;
		auto found = items.byKey.find(part.key);
		st.exists = found != items.byKey.end();
		st.madeBefore = made.contains(QString::fromStdString(part.key));
		if (st.exists) {
			st.current = readTransform(found->second);
			st.recorded = decodeTransform(itemString(found->second, kItemTransform).toStdString());
		}
		switch (decideItem(st)) {
		case ItemAction::Create: {
			obs_source_t *src = sharedSource(part, sp.tpl);
			if (!src)
				break;
			obs_sceneitem_t *item = obs_scene_add(scene, src);
			obs_source_release(src);
			if (!item)
				break;
			place(item, part);
			made << QString::fromStdString(part.key);
			break;
		}
		case ItemAction::Update: {
			// the same source as planned? (a new overlay of that kind replaces the old one)
			obs_source_t *src = sharedSource(part, sp.tpl);
			if (src && src != obs_sceneitem_get_source(found->second)) {
				obs_sceneitem_remove(found->second);
				if (obs_sceneitem_t *item = obs_scene_add(scene, src))
					place(item, part);
			} else {
				place(found->second, part);
			}
			if (src)
				obs_source_release(src);
			break;
		}
		case ItemAction::KeepMoved: {
			// moved in OBS: keep the position; only a link or device changes
			if (obs_source_t *src = sharedSource(part, sp.tpl))
				obs_source_release(src);
			break;
		}
		case ItemAction::KeepRemoved:
		case ItemAction::NotOurs:
			break;
		}
	}
	// the builder's pages no scene has any more (an older build's "overlay:chat" too)
	std::set<std::string> planned;
	for (const PlannedPart &part : sp.parts)
		planned.insert(part.key);
	for (const auto &[key, item] : itemsOf(scene).byKey) {
		if (planned.count(key) || !removableKey(key))
			continue;
		if (!decodeTransform(itemString(item, kItemTransform).toStdString()) &&
		    !made.contains(QString::fromStdString(key)))
			continue;
		obs_sceneitem_remove(item);
		made.removeAll(QString::fromStdString(key));
	}
	sceneTransition(sceneSource, findScene(layout_, sp.tpl), false);
	made.removeDuplicates();
	setSceneMade(sceneSource, made);
	obs_source_release(sceneSource);
	return true;
}

void SceneWriter::finish()
{
	const PlatformIds &p = ids();
	// Mic/Aux (channel 3) and, in a new collection, desktop audio (channel 1).
	if (!choices_.mic.isEmpty()) {
		obs_source_t *current = obs_get_output_source(3);
		if (!current) {
			if (const char *id = firstInput(p.mic)) {
				OBSDataAutoRelease s = obs_data_create();
				obs_data_set_string(s, p.micProp, choices_.mic.toUtf8().constData());
				obs_source_t *mic = obs_source_create(
					id, freeName(T("Scenes.Source.Mic")).toUtf8().constData(), s, nullptr);
				if (mic) {
					setPrivateString(mic, kSourceRole, QStringLiteral("mic"));
					obs_set_output_source(3, mic);
					made_.push_back(mic); // keeps the creation reference
				}
			}
		} else {
			if (privateString(current, kSourceRole) == QLatin1String("mic")) {
				OBSDataAutoRelease s = obs_data_create();
				obs_data_set_string(s, p.micProp, choices_.mic.toUtf8().constData());
				obs_source_update(current, s);
			}
			obs_source_release(current);
		}
	}
	if (fresh_) {
		obs_source_t *current = obs_get_output_source(1);
		if (current) {
			obs_source_release(current);
		} else if (const char *id = firstInput(p.desktop)) {
			OBSDataAutoRelease s = obs_data_create();
			obs_data_set_string(s, "device_id", "default");
			obs_source_t *desk = obs_source_create(
				id, freeName(T("Scenes.Source.Desktop")).toUtf8().constData(), s, nullptr);
			if (desk) {
				setPrivateString(desk, kSourceRole, QStringLiteral("desktop"));
				obs_set_output_source(1, desk);
				made_.push_back(desk);
			}
		}
		// A new collection's own empty "Scene" goes once ours are there.
		if (firstScene_) {
			obs_frontend_set_current_scene(firstScene_);
			for (const QString &name : defaultScenes_) {
				obs_source_t *s = obs_get_source_by_name(name.toUtf8().constData());
				if (!s)
					continue;
				obs_scene_t *scene = obs_scene_from_source(s);
				bool empty = true;
				obs_scene_enum_items(
					scene,
					[](obs_scene_t *, obs_sceneitem_t *, void *param) {
						*static_cast<bool *>(param) = false;
						return false;
					},
					&empty);
				if (empty && privateString(s, kSceneTemplate).isEmpty())
					obs_source_remove(s);
				obs_source_release(s);
			}
		}
		// A plain fade between the scenes.
		obs_frontend_source_list transitions = {};
		obs_frontend_get_transitions(&transitions);
		for (size_t i = 0; i < transitions.sources.num; ++i) {
			obs_source_t *t = transitions.sources.array[i];
			if (std::strcmp(obs_source_get_unversioned_id(t), "fade_transition") == 0) {
				obs_frontend_set_current_transition(t);
				obs_frontend_set_transition_duration(300);
				break;
			}
		}
		obs_frontend_source_list_free(&transitions);
	}
	obs_frontend_save();
}

void SceneWriter::rollback()
{
	for (obs_source_t *s : madeScenes_)
		obs_source_remove(s);
	for (obs_source_t *s : made_) {
		for (int ch = 1; ch <= 6; ++ch) {
			obs_source_t *out = obs_get_output_source(uint32_t(ch));
			if (out == s)
				obs_set_output_source(uint32_t(ch), nullptr);
			if (out)
				obs_source_release(out);
		}
		obs_source_remove(s);
	}
	firstScene_ = nullptr;
}

// ---------------------------------------------------------------------------

namespace {

// The plan for one existing builder scene, with what the collection already has.
ScenePlan planFor(SceneTemplate tpl, const Layout &layout)
{
	PlanInput in;
	in.templates = {tpl};
	obs_source_t *camera = findRole(QStringLiteral("camera"));
	obs_source_t *game = findRole(QStringLiteral("game"));
	in.camera = camera != nullptr;
	in.game = game ? GameMode::AnyFullscreen : GameMode::None;
	if (camera)
		obs_source_release(camera);
	if (game)
		obs_source_release(game);
	if (hasInputType(kBrowserId))
		in.overlays = planOverlays(layout);
	if (const LayoutScene *s = findScene(layout, tpl))
		if (const auto sc = sceneLayoutIn(*s))
			in.scenes.push_back(*sc);
	PlanResult r = planScenes(in);
	return r.scenes.empty() ? ScenePlan() : r.scenes.front();
}

} // namespace

int refreshOverlayLinks(const Layout &layout)
{
	// every page the builder made: "overlay:<id>" (plain link), "overlay:<id>@<scene>", "layers@<scene>"
	struct Pages {
		std::vector<std::pair<obs_source_t *, QString>> list; // new refs
	} pages;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			const QString role = privateString(source, kSourceRole);
			if (role.startsWith(QLatin1String("overlay:")) || role.startsWith(QLatin1String("layers@")) ||
			    role.startsWith(QLatin1String("screen@")))
				static_cast<Pages *>(param)->list.emplace_back(obs_source_get_ref(source), role);
			return true;
		},
		&pages);
	int changed = 0;
	for (auto &[src, role] : pages.list) {
		PlannedPart part;
		if (role.startsWith(QLatin1String("layers@"))) {
			part.role = PartRole::Layers;
			part.sceneId = role.mid(7).toStdString();
		} else if (role.startsWith(QLatin1String("screen@"))) {
			part.role = PartRole::Screen;
			part.sceneId = role.mid(7).toStdString();
		} else {
			part.role = PartRole::Overlay;
			const QString rest = role.mid(8);
			const int at = rest.indexOf(QLatin1Char('@'));
			part.overlayId = (at < 0 ? rest : rest.left(at)).toStdString();
			if (at >= 0)
				part.sceneId = rest.mid(at + 1).toStdString();
		}
		const QString url = pageUrl(part, layout);
		OBSDataAutoRelease cur = obs_source_get_settings(src);
		if (!url.isEmpty() && QString::fromUtf8(obs_data_get_string(cur, "url")) != url) {
			OBSDataAutoRelease st = obs_data_create();
			obs_data_set_string(st, "url", url.toUtf8().constData());
			obs_source_update(src, st);
			++changed;
		}
		obs_source_release(src);
	}
	return changed;
}

ApplyReport applyLayout(const Layout &layout, bool dryRun)
{
	ApplyReport report;
	std::set<OverlayKind> added, removed;
	QStringList addedOther;
	uint32_t cw = 1920, ch = 1080;
	canvasSize(cw, ch);
	obs_frontend_source_list list = {};
	const auto scenes = builderScenes(list);
	report.scenes = int(scenes.size());
	for (const auto &[sceneSource, tpl] : scenes) {
		const ScenePlan plan = planFor(tpl, layout);
		SceneReport sceneReport;
		sceneReport.name = QString::fromUtf8(obs_source_get_name(sceneSource));
		sceneReport.tpl = tpl;
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		QStringList made = sceneMade(sceneSource);
		SceneItems items = itemsOf(scene);
		std::set<std::string> planned;
		for (const PlannedPart &part : plan.parts) {
			planned.insert(part.key);
			ItemState st;
			auto found = items.byKey.find(part.key);
			st.exists = found != items.byKey.end();
			st.madeBefore = made.contains(QString::fromStdString(part.key));
			const bool page = isPage(part.role);
			// the source this part shows (pages: the builder's page of this role; cameras: the builder's camera)
			obs_source_t *wanted = page                            ? findRole(roleOf(part, tpl))
					       : part.role == PartRole::Camera ? findRole(QStringLiteral("camera"))
									       : nullptr;
			// the page's link and size first: where it goes (its crop) depends on its size
			if (!dryRun && page && wanted)
				if (obs_source_t *fresh = pageSource(part, layout, false))
					obs_source_release(fresh);
			const bool otherSource = st.exists && (page || part.role == PartRole::Camera) &&
						 obs_sceneitem_get_source(found->second) != wanted;
			if (st.exists) {
				st.current = readTransform(found->second);
				st.recorded = decodeTransform(itemString(found->second, kItemTransform).toStdString());
			}
			const ItemAction action = decideItem(st);
			if (part.role == PartRole::Overlay)
				++sceneReport.overlays;
			if (action == ItemAction::KeepMoved)
				++report.keptMoved;
			const ItemTransform target = targetTransform(part, cw, ch,
								     wanted ? wanted
								     : st.exists
									     ? obs_sceneitem_get_source(found->second)
									     : nullptr);
			const bool visibilityChanges = st.exists && action == ItemAction::Update &&
						       obs_sceneitem_visible(found->second) == part.hidden;
			if (action == ItemAction::Update && !otherSource &&
			    (!sameTransform(st.current, target) || visibilityChanges)) {
				++report.repositioned;
				++sceneReport.changes;
			}
			const bool adds =
				action == ItemAction::Create ||
				(otherSource && action != ItemAction::NotOurs && action != ItemAction::KeepRemoved);
			if (adds && (page || part.role == PartRole::Camera)) {
				if (part.role == PartRole::Overlay)
					added.insert(part.overlay);
				else
					addedOther << QString::fromLatin1(
						part.role == PartRole::Layers   ? "Scenes.Part.layers"
						: part.role == PartRole::Screen ? "Scenes.Part.screen"
										: "Scenes.Part.camera");
				++sceneReport.changes;
			}
			if (!dryRun && adds && (page || part.role == PartRole::Camera)) {
				obs_source_t *src = wanted ? obs_source_get_ref(wanted)
						    : page ? pageSource(part, layout, true)
							   : nullptr;
				if (src) {
					ItemTransform t = targetTransform(part, cw, ch, src);
					if (otherSource) {
						// keep where the old one was if the streamer moved it
						if (action == ItemAction::KeepMoved)
							t = st.current;
						obs_sceneitem_remove(found->second);
					}
					if (obs_sceneitem_t *item = obs_scene_add(scene, src)) {
						if (action == ItemAction::KeepMoved) {
							// the streamer's position, still theirs (no record)
							applyTransform(item, t);
							OBSDataAutoRelease d = obs_sceneitem_get_private_settings(item);
							obs_data_set_string(d, kItemKey, part.key.c_str());
						} else {
							setOwnedTransform(item, part.key, t);
						}
						obs_sceneitem_set_visible(item, !part.hidden);
						// the screen is the picture behind everything else in the scene
						if (part.role == PartRole::Screen)
							obs_sceneitem_set_order(item, OBS_ORDER_MOVE_BOTTOM);
					}
					made << QString::fromStdString(part.key);
					obs_source_release(src);
				}
			} else if (!dryRun && action == ItemAction::Update) {
				if (page) {
					// its link up to date
					if (obs_source_t *src = pageSource(part, layout, false))
						obs_source_release(src);
				}
				setOwnedTransform(found->second, part.key, target);
				obs_sceneitem_set_visible(found->second, !part.hidden);
			}
			if (wanted)
				obs_source_release(wanted);
		}
		// Pages no longer in the layout (deleted or switched off in BluFox, taken out of
		// the scene in the Studio, or an older build's page of a kind): the builder's item goes.
		for (const auto &[key, item] : items.byKey) {
			if (planned.count(key) || !removableKey(key))
				continue;
			if (!decodeTransform(itemString(item, kItemTransform).toStdString()) &&
			    !made.contains(QString::fromStdString(key)))
				continue;
			if (const auto kind = keyKind(key, layout))
				removed.insert(*kind);
			++sceneReport.changes;
			if (!dryRun) {
				obs_sceneitem_remove(item);
				made.removeAll(QString::fromStdString(key));
			}
		}
		if (sceneTransition(sceneSource, findScene(layout, tpl), dryRun)) {
			++report.transitions;
			++sceneReport.changes;
		}
		if (!dryRun) {
			made.removeDuplicates();
			setSceneMade(sceneSource, made);
		}
		report.perScene.push_back(sceneReport);
	}
	obs_frontend_source_list_free(&list);
	if (!dryRun)
		report.linksUpdated = refreshOverlayLinks(layout);
	for (OverlayKind k : added)
		if (!removed.count(k))
			report.added << overlayKindKey(k);
	for (OverlayKind k : removed)
		if (!added.count(k))
			report.removed << overlayKindKey(k);
	addedOther.removeDuplicates();
	report.added << addedOther;
	if (!dryRun)
		obs_frontend_save();
	return report;
}

PreviewKit::~PreviewKit()
{
	clear();
}

obs_source_t *PreviewKit::find(const QString &key) const
{
	for (const auto &[k, s] : sources_)
		if (k == key)
			return s;
	return nullptr;
}

obs_source_t *PreviewKit::keep(obs_source_t *s, const QString &key)
{
	if (s)
		sources_.emplace_back(key, s);
	return s;
}

void PreviewKit::showOnly(obs_source_t *s)
{
	if (s == shown_)
		return;
	if (shown_)
		obs_source_dec_showing(shown_);
	shown_ = s;
	if (shown_)
		obs_source_inc_showing(shown_);
}

void PreviewKit::clear()
{
	showOnly(nullptr);
	if (scene_) {
		obs_source_release(scene_);
		scene_ = nullptr;
	}
	sceneKey_.clear();
	for (auto &[k, s] : sources_) {
		(void)k;
		obs_source_release(s);
	}
	sources_.clear();
}

obs_source_t *PreviewKit::camera(const QString &device)
{
	const char *id = firstInput(ids().camera);
	if (device.isEmpty() || !id)
		return nullptr;
	const QString key = QStringLiteral("camera:") + device;
	if (obs_source_t *s = find(key)) {
		showOnly(s);
		return s;
	}
	// one camera at a time: another device's preview lets go of its camera first
	for (auto it = sources_.begin(); it != sources_.end();) {
		if (it->first.startsWith(QLatin1String("camera:"))) {
			if (shown_ == it->second)
				showOnly(nullptr);
			if (scene_) {
				obs_source_release(scene_);
				scene_ = nullptr;
				sceneKey_.clear();
			}
			obs_source_release(it->second);
			it = sources_.erase(it);
		} else {
			++it;
		}
	}
	OBSDataAutoRelease s = obs_data_create();
	obs_data_set_string(s, ids().cameraProp, device.toUtf8().constData());
	obs_source_t *src = keep(obs_source_create_private(id, "BluFox preview camera", s), key);
	showOnly(src);
	return src;
}

obs_source_t *PreviewKit::mic(const QString &device)
{
	const char *id = firstInput(ids().mic);
	if (device.isEmpty() || !id)
		return nullptr;
	const QString key = QStringLiteral("mic:") + device;
	if (obs_source_t *s = find(key))
		return s;
	for (auto it = sources_.begin(); it != sources_.end();) {
		if (it->first.startsWith(QLatin1String("mic:"))) {
			obs_source_release(it->second);
			it = sources_.erase(it);
		} else {
			++it;
		}
	}
	OBSDataAutoRelease s = obs_data_create();
	obs_data_set_string(s, ids().micProp, device.toUtf8().constData());
	return keep(obs_source_create_private(id, "BluFox preview mic", s), key);
}

obs_source_t *PreviewKit::scene(const ScenePlan &plan, const BuildChoices &choices, const Layout &layout)
{
	QStringList keyParts{QString::fromLatin1(templateId(plan.tpl)), choices.camera,
			     QString::number(int(choices.game.mode)), choices.game.window};
	for (const PlannedPart &part : plan.parts)
		keyParts << QString::fromStdString(part.key + "=" + part.overlayId + "@" + part.sceneId);
	const QString key = keyParts.join(QLatin1Char('\x1f'));
	if (scene_ && key == sceneKey_) {
		showOnly(scene_);
		return scene_;
	}
	showOnly(nullptr);
	if (scene_)
		obs_source_release(scene_);
	scene_ = nullptr;
	obs_scene_t *created = obs_scene_create_private("BluFox preview");
	if (!created)
		return nullptr;
	scene_ = obs_source_get_ref(obs_scene_get_source(created));
	obs_scene_release(created);
	sceneKey_ = key;
	const PlatformIds &p = ids();
	uint32_t cw = 1920, ch = 1080;
	canvasSize(cw, ch);
	for (const PlannedPart &part : plan.parts) {
		obs_source_t *src = nullptr;
		switch (part.role) {
		case PartRole::Background: {
			const QString k = QStringLiteral("bg:%1").arg(part.color);
			src = find(k);
			if (!src) {
				if (const char *id = firstInput(p.color)) {
					OBSDataAutoRelease s = obs_data_create();
					obs_data_set_int(s, "color", obsColor(part.color));
					obs_data_set_int(s, "width", cw);
					obs_data_set_int(s, "height", ch);
					src = keep(obs_source_create_private(id, "BluFox preview background", s), k);
				}
			}
			break;
		}
		case PartRole::Title:
		case PartRole::Subtitle: {
			const QString k = QStringLiteral("text:%1:%2")
						  .arg(QString::fromLatin1(templateId(plan.tpl)),
						       QString::fromStdString(part.key));
			src = find(k);
			if (!src) {
				if (const char *id = firstInput(p.text)) {
					OBSDataAutoRelease s = obs_data_create();
					textSettings(s, id, T(QString::fromStdString(part.textKey)),
						     int(part.textSize * ch / 1080), part.color);
					src = keep(obs_source_create_private(id, "BluFox preview text", s), k);
				}
			}
			break;
		}
		case PartRole::Camera:
			src = find(QStringLiteral("camera:") + choices.camera);
			if (!src && !choices.camera.isEmpty()) {
				if (const char *id = firstInput(p.camera)) {
					OBSDataAutoRelease s = obs_data_create();
					obs_data_set_string(s, p.cameraProp, choices.camera.toUtf8().constData());
					src = keep(obs_source_create_private(id, "BluFox preview camera", s),
						   QStringLiteral("camera:") + choices.camera);
				}
			}
			break;
		case PartRole::Game:
#if defined(_WIN32)
			// Game capture shows the game once one runs (Windows only).
			if (choices.game.mode == GameMode::AnyFullscreen || choices.game.mode == GameMode::Window) {
				const QString k = QStringLiteral("game:%1").arg(choices.game.window);
				src = find(k);
				if (!src) {
					OBSDataAutoRelease s = obs_data_create();
					obs_data_set_string(s, "capture_mode",
							    choices.game.mode == GameMode::Window ? "window"
												  : "any_fullscreen");
					if (choices.game.mode == GameMode::Window)
						obs_data_set_string(s, "window",
								    choices.game.window.toUtf8().constData());
					src = keep(obs_source_create_private("game_capture", "BluFox preview game", s),
						   k);
				}
			}
#elif !defined(__APPLE__)
			// X11's screen capture asks nobody; PipeWire's would open a system
			// dialog, so that one is not previewed.
			if (choices.game.mode == GameMode::Screen) {
				const char *id = firstInput(p.screen);
				if (id && std::strncmp(id, "xshm_input", 10) == 0) {
					src = find(QStringLiteral("screen"));
					if (!src) {
						OBSDataAutoRelease s = obs_data_create();
						src = keep(obs_source_create_private(id, "BluFox preview screen", s),
							   QStringLiteral("screen"));
					}
				}
			}
#endif
			break;
		case PartRole::Overlay:
		case PartRole::Layers:
		case PartRole::Screen: {
			const QString k = roleOf(part, plan.tpl);
			src = find(k);
			const QString url = pageUrl(part, layout);
			if (!src && !url.isEmpty() && hasInputType(kBrowserId)) {
				OBSDataAutoRelease s = obs_data_create();
				browserPageSettings(s, url, cw, ch, false);
				src = keep(obs_source_create_private(kBrowserId, "BluFox preview overlay", s), k);
			}
			break;
		}
		}
		if (!src)
			continue;
		if (obs_sceneitem_t *item = obs_scene_add(obs_scene_from_source(scene_), src)) {
			applyTransform(item, targetTransform(part, cw, ch, src));
			obs_sceneitem_set_visible(item, !part.hidden);
		}
	}
	showOnly(scene_);
	return scene_;
}

bool currentHasBuilderScenes()
{
	obs_frontend_source_list list = {};
	const bool any = !builderScenes(list).empty();
	obs_frontend_source_list_free(&list);
	return any;
}

std::vector<OverlayKind> placedOverlayKinds()
{
	std::set<OverlayKind> kinds;
	obs_frontend_source_list list = {};
	for (const auto &[scene, tpl] : builderScenes(list)) {
		(void)tpl;
		for (const auto &[key, item] : itemsOf(obs_scene_from_source(scene)).byKey) {
			(void)item;
			if (key.rfind("overlay:", 0) == 0)
				if (const auto k = parseOverlayKind(key.substr(8)))
					kinds.insert(*k);
		}
	}
	obs_frontend_source_list_free(&list);
	return std::vector<OverlayKind>(kinds.begin(), kinds.end());
}

} // namespace blufox
