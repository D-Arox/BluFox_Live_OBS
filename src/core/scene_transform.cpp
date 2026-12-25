// SPDX-License-Identifier: GPL-2.0-or-later
#include "scene_transform.hpp"

#include <cmath>

namespace blufox {

namespace {

constexpr double kPi = 3.14159265358979323846;

// (x, y) turned by 'deg' clockwise on a canvas whose y grows downwards.
Point turn(double x, double y, double deg)
{
	const double a = deg * kPi / 180.0;
	return {x * std::cos(a) - y * std::sin(a), x * std::sin(a) + y * std::cos(a)};
}

} // namespace

ItemTransform partTransform(const PlannedPart &part, double canvasW, double canvasH, double sourceW, double sourceH)
{
	const double sx = canvasW / kRefWidth;
	const double sy = canvasH / kRefHeight;
	const double w = part.rect.w * sx;
	const double h = part.rect.h * sy;
	ItemTransform t;
	t.alignment = kObsAlignLeft | kObsAlignTop;
	t.rot = float(part.rotation);
	if (part.rotation == 0) {
		t.posX = float(part.rect.x * sx);
		t.posY = float(part.rect.y * sy);
	} else {
		// OBS turns an item around its alignment point (here the top left): put
		// that corner where it lands when the box turns around its centre
		const double cx = part.rect.x * sx + w / 2;
		const double cy = part.rect.y * sy + h / 2;
		const Point corner = turn(-w / 2, -h / 2, part.rotation);
		t.posX = float(cx + corner.x);
		t.posY = float(cy + corner.y);
	}
	t.scaleX = 1.0f;
	t.scaleY = 1.0f;
	Crop crop = part.crop;
	switch (part.fit) {
	case Fit::Stretch:
		t.boundsType = kObsBoundsStretch;
		// a page's crop is in 1920 x 1080 page pixels; a page made at the canvas's
		// size (2560 x 1440, say) is cut by the same share of it
		if ((part.role == PartRole::Overlay || part.role == PartRole::Layers ||
		     part.role == PartRole::Screen) &&
		    sourceW > 0 && sourceH > 0 && (sourceW != kRefWidth || sourceH != kRefHeight)) {
			const double kx = sourceW / kRefWidth, ky = sourceH / kRefHeight;
			crop.left = int(std::lround(crop.left * kx));
			crop.right = int(std::lround(crop.right * kx));
			crop.top = int(std::lround(crop.top * ky));
			crop.bottom = int(std::lround(crop.bottom * ky));
		}
		break;
	case Fit::Contain:
		t.boundsType = kObsBoundsScaleInner;
		break;
	case Fit::Shrink:
		t.boundsType = kObsBoundsMaxOnly;
		break;
	case Fit::Cover: {
		// after the crop the source has the box's shape: stretching it to the box is exact
		t.boundsType = kObsBoundsStretch;
		const bool known = sourceW > 0 && sourceH > 0;
		crop = coverCrop(known ? sourceW : 1920, known ? sourceH : 1080, part.rect, part.hasCover, part.cover);
		break;
	}
	}
	t.boundsAlignment = kObsAlignCenter;
	t.boundsX = float(w);
	t.boundsY = float(h);
	t.cropLeft = crop.left;
	t.cropTop = crop.top;
	t.cropRight = crop.right;
	t.cropBottom = crop.bottom;
	return t;
}

std::array<Point, 4> transformCorners(const ItemTransform &t)
{
	const double w = t.boundsX, h = t.boundsY;
	std::array<Point, 4> out;
	const double local[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
	for (int i = 0; i < 4; ++i) {
		const Point p = turn(local[i][0], local[i][1], t.rot);
		out[size_t(i)] = {t.posX + p.x, t.posY + p.y};
	}
	return out;
}

} // namespace blufox
