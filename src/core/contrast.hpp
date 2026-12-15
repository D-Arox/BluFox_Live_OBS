// SPDX-License-Identifier: GPL-2.0-or-later
// WCAG 2.x contrast helpers. The dock takes its colours from the active OBS
// theme and uses these to make sure secondary text stays at 4.5:1 or better.
#pragma once

#include <cstdint>

namespace blufox {

struct Rgb {
	uint8_t r = 0;
	uint8_t g = 0;
	uint8_t b = 0;
};

constexpr double kMinTextContrast = 4.5;

double relativeLuminance(Rgb c);
double contrastRatio(Rgb a, Rgb b);
bool isDark(Rgb background);

// Linear mix: t = 0 gives a, t = 1 gives b.
Rgb mix(Rgb a, Rgb b, double t);

// Returns 'fg', or the smallest step from 'fg' towards black or white
// (whichever helps) that reaches 'minRatio' against 'bg'.
Rgb ensureContrast(Rgb fg, Rgb bg, double minRatio = kMinTextContrast);

// Dark or light text for a coloured button, whichever has more contrast.
Rgb textOn(Rgb background);

// The BluFox Live ember accent. Used only for the logo and primary buttons.
constexpr Rgb kEmber{0xff, 0x6a, 0x3d};

} // namespace blufox
