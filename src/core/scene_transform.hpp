// SPDX-License-Identifier: GPL-2.0-or-later
// Where a planned part goes in OBS: the scene item transform (position,
// rotation, bounds, crop) for a part on a canvas of any size. Pure C++17 (no
// OBS), so the mapping from BluFox's layout to OBS is unit tested. The numbers
// are OBS's own (obs.h: OBS_ALIGN_*, enum obs_bounds_type); obs_scenes.cpp
// checks them against the headers at compile time.
#pragma once

#include "scene_ownership.hpp"
#include "scene_plan.hpp"

#include <array>

namespace blufox {

constexpr uint32_t kObsAlignCenter = 0;
constexpr uint32_t kObsAlignLeft = 1u << 0;
constexpr uint32_t kObsAlignRight = 1u << 1;
constexpr uint32_t kObsAlignTop = 1u << 2;
constexpr uint32_t kObsAlignBottom = 1u << 3;
constexpr int kObsBoundsStretch = 1;
constexpr int kObsBoundsScaleInner = 2;
constexpr int kObsBoundsMaxOnly = 6;

struct Point {
	double x = 0, y = 0;
};

// The item transform for 'part' on a canvas of canvasW x canvasH. 'sourceW' x
// 'sourceH': the source's own size, used by Fit::Cover to crop it to the
// rectangle's shape (0 or less: not known yet, a 16:9 picture is assumed),
// and by pages (overlay, layers, screen) whose size is not 1920 x 1080: their
// crop, given in 1920 x 1080 page pixels, is scaled to the page's size.
// The item is aligned at its top left; a rotation turns it around the
// rectangle's centre, as the Studio does, so the position is the rotated
// top-left corner.
ItemTransform partTransform(const PlannedPart &part, double canvasW, double canvasH, double sourceW = 0,
			    double sourceH = 0);

// The canvas corners of an item placed with 't' whose bounds are filled
// (stretch, or a cropped source with the bounds' shape), clockwise from the
// top left. For tests and the painted preview.
std::array<Point, 4> transformCorners(const ItemTransform &t);

} // namespace blufox
