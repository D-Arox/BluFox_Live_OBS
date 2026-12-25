// SPDX-License-Identifier: GPL-2.0-or-later
// Other canvases (BluFox's own vertical canvas, or one from another plugin) that
// an output can stream instead of the main one. Uses the libobs canvas API from
// OBS 31.1 on; before that, BluFox's vertical picture (a view with its own
// video output, scenes/vertical_canvas.hpp) is the only other one.
#pragma once

#include <obs.h>

#include <QString>
#include <QVector>

namespace blufox {

struct CanvasInfo {
	QString uuid;
	QString name;
	int width = 0;
	int height = 0;
	int fps = 0;
};

bool canvasApiAvailable();

// Canvases other than the main one, without preview/temporary canvases.
QVector<CanvasInfo> listOtherCanvases();

// Looks a canvas up by uuid. Returns false when it does not exist (any more).
bool findCanvas(const QString &uuid, CanvasInfo *info);

// Holds a reference on a canvas while an output streams it.
class CanvasRef {
public:
	CanvasRef() = default;
	~CanvasRef() { reset(); }
	CanvasRef(const CanvasRef &) = delete;
	CanvasRef &operator=(const CanvasRef &) = delete;

	bool acquire(const QString &uuid);
	void reset();
	video_t *video() const;

private:
	void *canvas_ = nullptr; // obs_canvas_t * with OBS >= 31.1
	bool view_ = false;      // the vertical picture's view (OBS before 31.1)
};

} // namespace blufox
