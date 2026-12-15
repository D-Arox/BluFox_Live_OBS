// SPDX-License-Identifier: GPL-2.0-or-later
#include "contrast.hpp"

#include <algorithm>
#include <cmath>

namespace blufox {

namespace {

double channel(uint8_t v)
{
	const double c = v / 255.0;
	return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

uint8_t lerp(uint8_t a, uint8_t b, double t)
{
	const double v = a + (static_cast<double>(b) - a) * t;
	return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}

} // namespace

double relativeLuminance(Rgb c)
{
	return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}

double contrastRatio(Rgb a, Rgb b)
{
	const double la = relativeLuminance(a);
	const double lb = relativeLuminance(b);
	const double hi = std::max(la, lb);
	const double lo = std::min(la, lb);
	return (hi + 0.05) / (lo + 0.05);
}

bool isDark(Rgb background)
{
	return relativeLuminance(background) < 0.18;
}

Rgb mix(Rgb a, Rgb b, double t)
{
	t = std::clamp(t, 0.0, 1.0);
	return Rgb{lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)};
}

Rgb ensureContrast(Rgb fg, Rgb bg, double minRatio)
{
	if (contrastRatio(fg, bg) >= minRatio)
		return fg;
	const Rgb target = isDark(bg) ? Rgb{255, 255, 255} : Rgb{0, 0, 0};
	for (int step = 1; step <= 20; ++step) {
		const Rgb candidate = mix(fg, target, step / 20.0);
		if (contrastRatio(candidate, bg) >= minRatio)
			return candidate;
	}
	return target;
}

Rgb textOn(Rgb background)
{
	const Rgb dark{0x16, 0x18, 0x1f};
	const Rgb light{0xff, 0xff, 0xff};
	return contrastRatio(dark, background) >= contrastRatio(light, background) ? dark : light;
}

} // namespace blufox
