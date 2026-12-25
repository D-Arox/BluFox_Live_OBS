// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's own colours (src/core/brand.hpp) keep every text pair readable.
#include "brand.hpp"
#include "check.hpp"
#include "contrast.hpp"

#include <initializer_list>

using namespace blufox;
using namespace blufox::brand;

int main()
{
	// Every background the dock draws text on is dark.
	for (const Rgb &bg : {kPage, kSurface, kRaised, kOverlay})
		CHECK(isDark(bg));

	// The three text levels, the accent used as link text and the state
	// colours reach 4.5:1 on the page, on cards and on raised parts.
	for (const Rgb &bg : {kPage, kSurface, kRaised}) {
		for (const Rgb &fg :
		     {kText1, kText2, kText3, kCoral, kGreen, kAmber, kRedText, kBlue, kRaidText, kLiveText, kFocus})
			CHECK(contrastRatio(fg, bg) >= kMinTextContrast);
	}
	// The primary button: near-black on coral.
	CHECK(contrastRatio(kOnCoral, kCoral) >= kMinTextContrast);
	CHECK(contrastRatio(kOnCoral, kCoralHover) >= kMinTextContrast);
	// Small tags on the Preview blue.
	CHECK(contrastRatio(kOnBlue, kBlue) >= kMinTextContrast);
	// The Offline dot is a state mark: 3:1 is enough.
	CHECK(contrastRatio(kIdle, kPage) >= 3.0);
	// The levels keep their order: primary is the brightest, muted the dimmest.
	CHECK(relativeLuminance(kText1) > relativeLuminance(kText2));
	CHECK(relativeLuminance(kText2) > relativeLuminance(kText3));
	// Hairlines stay subtle: none of them is a line you read as a border box.
	CHECK(kBorderSubtle < kBorderDefault && kBorderDefault < kBorderStrong && kBorderStrong < 0.5);

	TEST_MAIN_END();
}
