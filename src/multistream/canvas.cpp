// SPDX-License-Identifier: GPL-2.0-or-later
#include "canvas.hpp"

#include <obs-config.h>

#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(31, 1, 0)
#define BLUFOX_HAVE_CANVAS_API 1
#else
#define BLUFOX_HAVE_CANVAS_API 0
#endif

namespace blufox {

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
	if (canvas_) {
		obs_canvas_release(static_cast<obs_canvas_t *>(canvas_));
		canvas_ = nullptr;
	}
}

video_t *CanvasRef::video() const
{
	return canvas_ ? obs_canvas_get_video(static_cast<obs_canvas_t *>(canvas_)) : nullptr;
}

#else

QVector<CanvasInfo> listOtherCanvases()
{
	return {};
}

bool findCanvas(const QString &, CanvasInfo *)
{
	return false;
}

bool CanvasRef::acquire(const QString &)
{
	return false;
}

void CanvasRef::reset()
{
	canvas_ = nullptr;
}

video_t *CanvasRef::video() const
{
	return nullptr;
}

#endif

} // namespace blufox
