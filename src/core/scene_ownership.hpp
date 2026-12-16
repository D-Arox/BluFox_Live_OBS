// SPDX-License-Identifier: GPL-2.0-or-later
// Which scene items the scene builder may change later, and unique names.
// Pure C++17 (no OBS, no Qt), unit tested.
//
// When the builder places an item it remembers the transform it set (stored
// in the item's private settings inside OBS's scene collection). When a layout
// is applied again, an item whose transform still matches is the builder's to
// move; one that differs was moved or resized by the streamer in OBS and is
// left exactly where they put it. An item the builder made that is gone was
// removed by the streamer and is not added back. Items the builder never made
// are never touched.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace blufox {

// The parts of an OBS scene item's transform that a person can change
// (obs_transform_info plus the crop).
struct ItemTransform {
	float posX = 0, posY = 0;
	float rot = 0;
	float scaleX = 1, scaleY = 1;
	uint32_t alignment = 5; // OBS_ALIGN_TOP | OBS_ALIGN_LEFT
	int boundsType = 0;     // enum obs_bounds_type
	uint32_t boundsAlignment = 0;
	float boundsX = 0, boundsY = 0;
	int cropLeft = 0, cropTop = 0, cropRight = 0, cropBottom = 0;
};

// Equal within what OBS's own rounding and float storage can change: 0.5 px
// for positions and bounds, 1/1000 for scale, 0.05 degrees. Crop, alignment
// and bounds type must match exactly.
bool sameTransform(const ItemTransform &a, const ItemTransform &b);

// A short text form for the item's private settings ("v1;..."); parse returns
// nothing for anything else (an older or damaged record counts as unknown).
std::string encodeTransform(const ItemTransform &t);
std::optional<ItemTransform> decodeTransform(std::string_view text);

enum class ItemAction {
	Create,      // not there and never made: add it
	Update,      // the builder's, unmoved: set the new transform
	KeepMoved,   // the builder's, moved in OBS: leave it where it is
	KeepRemoved, // the builder made it and the streamer removed it: don't add it back
	NotOurs,     // there, but the builder never made it (or lost its record): never touch
};

struct ItemState {
	bool exists = false;
	bool madeBefore = false;               // the scene's list of keys the builder made has it
	std::optional<ItemTransform> recorded; // what the builder set last time
	ItemTransform current;                 // what it is now (only when exists)
};

ItemAction decideItem(const ItemState &s);

// Unique names. 'base' when free, otherwise "base 2", "base 3", ... Names
// compare without regard to ASCII case (OBS's scene collection files and
// Windows paths don't tell "BluFox Live" and "blufox live" apart).
bool sameName(std::string_view a, std::string_view b);
std::string uniqueName(const std::string &base, const std::vector<std::string> &taken);

// Keys made by the builder in a scene, stored as one line ("camera|overlay:chat").
std::string joinKeys(const std::vector<std::string> &keys);
std::vector<std::string> splitKeys(std::string_view text);

} // namespace blufox
