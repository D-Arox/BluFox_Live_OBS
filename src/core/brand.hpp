// SPDX-License-Identifier: GPL-2.0-or-later
// The BluFox Live look of the dock, in one place.
//
// These are the BluFox dashboard's tokens for its dark "ice" theme with the
// Live product colours (data-theme="ice", data-product="live"), the same
// values the dock's design boards are drawn with. The dock is a branded
// panel: it uses these instead of the colours of the active OBS theme.
// Everything that needs a colour, size or font of the dock reads it from
// here (src/ui/theme.cpp turns these into the style sheet and QFonts).
#pragma once

#include "contrast.hpp"

namespace blufox {

namespace brand {

// Backgrounds, from back to front.
constexpr Rgb kPage{0x07, 0x09, 0x10};    // --bg-page
constexpr Rgb kSurface{0x0c, 0x12, 0x20}; // --bg-surface: cards, lists, tiles
constexpr Rgb kRaised{0x12, 0x1a, 0x2b};  // --bg-raised: the current tab, pills, menus
constexpr Rgb kOverlay{0x18, 0x22, 0x36}; // --bg-overlay

// Hairlines and the hover wash are this blue-grey at a low opacity.
constexpr Rgb kHairline{0xa0, 0xc4, 0xe1};
constexpr double kBorderSubtle = 0.07;  // --border-subtle: cards, header and tab lines
constexpr double kBorderDefault = 0.12; // --border-default: buttons, pills, fields
constexpr double kBorderStrong = 0.24;  // --border-strong
constexpr double kHover = 0.05;         // --bg-hover
// Text fields: the page colour at 55 % (--bg-inset).
constexpr double kInset = 0.55;

// Text levels.
constexpr Rgb kText1{0xe8, 0xf0, 0xf8}; // --text-primary
constexpr Rgb kText2{0xa9, 0xba, 0xd0}; // --text-secondary
constexpr Rgb kText3{0x7f, 0x92, 0xaa}; // --text-muted

// The Live accent: coral. Text on a coral fill is near-black on the primary
// button and white on small tags (On air, badges, the current scene).
constexpr Rgb kCoral{0xff, 0x6a, 0x3d};
constexpr Rgb kCoralHover{0xff, 0x7f, 0x57};
constexpr Rgb kOnCoral{0x1a, 0x0b, 0x05};
constexpr double kCoralSoft = 0.12; // tinted fills (#ff6a3d1f)
constexpr double kCoralLine = 0.27; // thin coral borders (#ff6a3d44)
constexpr double kCoralRing = 0.33; // the chosen option's ring (#ff6a3d55)
constexpr double kCoralWash = 0.08; // the top of the queue card (#ff6a3d14)

// Live status.
constexpr Rgb kLiveRed{0xff, 0x3b, 0x4a};
constexpr Rgb kLiveText{0xff, 0x6b, 0x75};
constexpr Rgb kLiveTime{0xff, 0xb3, 0xb8};
constexpr Rgb kSlimTime{0xff, 0x9a, 0xa1};
constexpr double kLiveSoft = 0.12; // the LIVE pill (#ff3b4a1f)

// States and platforms.
constexpr Rgb kGreen{0x5f, 0xd3, 0x9a};
constexpr Rgb kAmber{0xf0, 0xc0, 0x66};
constexpr Rgb kRed{0xff, 0x5a, 0x5f};     // End stream's outline (at 33 %)
constexpr Rgb kRedText{0xff, 0x7b, 0x80}; // End stream's text, errors
constexpr Rgb kBlue{0x6a, 0xa8, 0xff};    // Preview
constexpr Rgb kOnBlue{0x08, 0x14, 0x2b};
constexpr Rgb kPurple{0x91, 0x46, 0xff}; // Twitch, the raid card
constexpr Rgb kRaidText{0xc9, 0xa6, 0xff};
constexpr Rgb kIdle{0x6b, 0x75, 0x88};  // the Offline dot
constexpr Rgb kFocus{0xa0, 0xc4, 0xe1}; // --focus-ring
constexpr Rgb kChatText{0xdb, 0xe3, 0xef};
constexpr Rgb kFrame{0x2c, 0x33, 0x43}; // the floating mini bar's outline

// Type: Inter for everything, Space Grotesk for the few large headings.
// Both ship with the plugin (data/fonts, SIL Open Font License 1.1).
constexpr const char *kFontFamily = "Inter";
constexpr const char *kDisplayFamily = "Space Grotesk";

} // namespace brand

} // namespace blufox
