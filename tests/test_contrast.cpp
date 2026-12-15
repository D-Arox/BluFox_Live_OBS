// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "contrast.hpp"

using namespace blufox;

int main()
{
	const Rgb black{0, 0, 0};
	const Rgb white{255, 255, 255};
	CHECK(contrastRatio(black, white) > 20.9 && contrastRatio(black, white) < 21.1);
	CHECK(contrastRatio(white, white) < 1.01);

	// Text on the ember primary button must reach 4.5:1
	const Rgb onEmber = textOn(kEmber);
	CHECK(contrastRatio(onEmber, kEmber) >= kMinTextContrast);

	// OBS theme backgrounds: Yami (dark), Acri (dark blue), light
	const Rgb backgrounds[] = {{0x1f, 0x21, 0x2a},
				   {0x18, 0x18, 0x1f},
				   {0x0c, 0x10, 0x1f},
				   {0xf0, 0xf0, 0xf0},
				   {0xff, 0xff, 0xff}};
	const Rgb greys[] = {{0x8a, 0x90, 0xa0}, {0x60, 0x60, 0x60}, {0xa0, 0xa0, 0xa0}, {0x3b, 0x3f, 0x4b}};
	for (const Rgb &bg : backgrounds) {
		for (const Rgb &fg : greys) {
			const Rgb fixed = ensureContrast(fg, bg);
			CHECK(contrastRatio(fixed, bg) >= kMinTextContrast);
		}
	}
	// Colours that are already fine are kept
	const Rgb text{0xe6, 0xe8, 0xee};
	const Rgb dark{0x1f, 0x21, 0x2a};
	const Rgb kept = ensureContrast(text, dark);
	CHECK(kept.r == text.r && kept.g == text.g && kept.b == text.b);

	CHECK(isDark(dark));
	CHECK(!isDark(white));

	TEST_MAIN_END();
}
