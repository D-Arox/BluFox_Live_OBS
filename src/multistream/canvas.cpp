// SPDX-License-Identifier: GPL-2.0-or-later
#include "canvas.hpp"

#include "../scenes/vertical_canvas.hpp"

#include <obs-config.h>

#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(31, 1, 0)
#define BLUFOX_HAVE_CANVAS_API 1
#else
#define BLUFOX_HAVE_CANVAS_API 0
#endif

namespace blufox {

namespace {

// The vertical picture on OBS before 31.1 (VerticalCanvas, View mode): offered as a canvas too.
bool viewCanvas(CanvasInfo *info)
{
	const VerticalCanvas &v = VerticalCanvas::instance();
	if (v.mode() != VerticalCanvas::Mode::View || !v.viewVideo())
		return false;
	obs_video_info ovi = {};
	obs_get_video_info(&ovi);
	info->uuid = QString::fromLatin1(kVerticalViewUuid);
	info->name = QString::fromLatin1(kVerticalName);
	info->width = int(kVerticalWidth);
	info->height = int(kVerticalHeight);
	info->fps = ovi.fps_den ? static_cast<int>(ovi.fps_num / ovi.fps_den) : 0;
	return true;
}

bool isViewUuid(const QString &uuid)
{
	return uuid == QLatin1String(kVerticalViewUuid);
}

} // namespace

bool canvasApiAvailable()
{
	return BLUFOX_HAVE_CANVAS_API != 0;
}

#if BLUFOX_HAVE_CANVAS_API

namespace {

bool describeCanvas(obs_canvas_t *canvas, CanvasInfo *info)
{
	if (!canvas)
		return false;
	info->uuid = QString::fromUtf8(obs_canvas_get_uuid(canvas));
	info->name = QString::fromUtf8(obs_canvas_get_name(canvas));
	obs_video_info ovi = {};
	if (obs_canvas_get_video_info(canvas, &ovi)) {
		info->width = static_cast<int>(ovi.output_width);
		info->height = static_cast<int>(ovi.output_height);
		info->fps = ovi.fps_den ? static_cast<int>(ovi.fps_num / ovi.fps_den) : 0;
	}
	return true;
}

} // namespace

QVector<CanvasInfo> listOtherCanvases()
{
	QVector<CanvasInfo> list;
	CanvasInfo view;
	if (viewCanvas(&view))
		list.push_back(view);
	obs_enum_canvases(
		[](void *param, obs_canvas_t *canvas) {
			auto *out = static_cast<QVector<CanvasInfo> *>(param);
			const uint32_t flags = obs_canvas_get_flags(canvas);
			if (flags & (MAIN | EPHEMERAL))
				return true;
			if (!obs_canvas_get_video(canvas))
				return true;
			CanvasInfo info;
			if (describeCanvas(canvas, &info))
				out->push_back(info);
			return true;
		},
		&list);
	return list;
}

bool findCanvas(const QString &uuid, CanvasInfo *info)
{
	if (isViewUuid(uuid))
		return viewCanvas(info);
	if (uuid.isEmpty())
		return false;
	obs_canvas_t *canvas = obs_get_canvas_by_uuid(uuid.toUtf8().constData());
	if (!canvas)
		return false;
	const bool ok = describeCanvas(canvas, info) && obs_canvas_get_video(canvas) != nullptr;
	obs_canvas_release(canvas);
	return ok;
}

bool CanvasRef::acquire(const QString &uuid)
{
	reset();
	if (isViewUuid(uuid)) {
		CanvasInfo info;
		view_ = viewCanvas(&info);
		return view_;
	}
	if (uuid.isEmpty())
		return false;
	obs_canvas_t *canvas = obs_get_canvas_by_uuid(uuid.toUtf8().constData());
	if (!canvas)
		return false;
	if (!obs_canvas_get_video(canvas)) {
		obs_canvas_release(canvas);
		return false;
	}
	canvas_ = canvas;
	return true;
}

void CanvasRef::reset()
{
	view_ = false;
	if (canvas_) {
		obs_canvas_release(static_cast<obs_canvas_t *>(canvas_));
		canvas_ = nullptr;
	}
}

video_t *CanvasRef::video() const
{
	if (view_)
		return VerticalCanvas::instance().viewVideo();
	return canvas_ ? obs_canvas_get_video(static_cast<obs_canvas_t *>(canvas_)) : nullptr;
}

#else

QVector<CanvasInfo> listOtherCanvases()
{
	QVector<CanvasInfo> list;
	CanvasInfo view;
	if (viewCanvas(&view))
		list.push_back(view);
	return list;
}

bool findCanvas(const QString &uuid, CanvasInfo *info)
{
	return isViewUuid(uuid) && viewCanvas(info);
}

bool CanvasRef::acquire(const QString &uuid)
{
	reset();
	CanvasInfo info;
	view_ = isViewUuid(uuid) && viewCanvas(&info);
	return view_;
}

void CanvasRef::reset()
{
	canvas_ = nullptr;
	view_ = false;
}

video_t *CanvasRef::video() const
{
	return view_ ? VerticalCanvas::instance().viewVideo() : nullptr;
}

#endif

} // namespace blufox
