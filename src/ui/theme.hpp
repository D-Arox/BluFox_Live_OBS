// SPDX-License-Identifier: GPL-2.0-or-later
// Colours, type and the style sheets of the dock, setup and Settings.
//
// The dock, its chat window and its mini bar are a branded panel: they use the
// BluFox Live look (brandColors(), the tokens in core/brand.hpp, Inter and
// Space Grotesk) whatever the OBS theme is. Setup, Settings and the scene
// builder take their neutrals from the active OBS theme's palette
// (themeColors()); there only the ember accent, the live red and the state
// colours are ours. Every text pair is kept at 4.5:1 or better, state dots at
// 3:1. Light OBS themes get darker state colours.
#pragma once

#include "../core/contrast.hpp"
#include "../core/platforms.hpp"
#include "../core/status.hpp"

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPalette>
#include <QPixmap>
#include <QString>
#include <QWidget>

namespace blufox {

struct ThemeColors {
	bool dark = true;
	QColor background; // the window (OBS palette)
	QColor base;       // grouped lists and cards
	QColor raised;     // hover, chips
	QColor line;       // dividers
	QColor button;     // secondary buttons
	QColor buttonBorder;
	QColor field; // text fields
	QColor menu;  // menus and sheets
	QColor text;
	QColor text2; // secondary text, 4.5:1 on background and base
	QColor text3; // tertiary text, 4.5:1 on background and base
	QColor ember;
	QColor onEmber;
	QColor emberText; // links, 4.5:1
	QColor focus;
	QColor ok, warn, bad, info, idle;
	QColor live;     // the status band while live
	QColor onLive;   // white on the live red (6.4:1)
	QColor liveSub;  // the band's subline while live
	QColor danger;   // the filled "End stream" in the confirm sheet
	QColor onDanger; // white

	// Set by brandColors() only; themeColors() fills them from the above.
	bool brand = false;
	QColor overlay;
	QColor lineDefault; // buttons, pills, fields
	QColor lineStrong;
	QColor hover;     // the hover wash
	QColor liveRed;   // the LIVE dot
	QColor liveText;  // LIVE and the time while live
	QColor liveTime;  // the running time in the LIVE pill
	QColor switchOff; // a switch that is off: fill, ring, knob
	QColor switchRing;
	QColor switchKnobOff;
};

// Colours from the OBS theme's palette (setup, Settings, scene builder).
ThemeColors themeColors(const QPalette &palette);
// The BluFox Live look (the dock, its chat window and mini bar).
ThemeColors brandColors();

// Adds the fonts in 'dir' (data/fonts: Inter, Space Grotesk) to the
// application's font database, for the dock only; OBS's own font is never
// changed. Call once, after OBS has made its QApplication.
void loadBrandFonts(const QString &dir);
// Inter at 'px' logical pixels (fractions kept, e.g. 12.5) and 'weight'
// (400 to 700); 'display' gives Space Grotesk for large headings.
QFont brandFont(qreal px, int weight, bool display = false);

QColor stateColor(const ThemeColors &c, OutputState state);
QString stateText(OutputState state);

// Platform logos as the boards draw them: a rounded square in the brand
// colour with the white (Kick: black) mark. 'px' is the logical size.
QPixmap platformTile(Platform p, int px, qreal dpr);
QIcon platformIcon(Platform p);
// The BluFox fox mark (PNG with transparency).
QPixmap foxMark(int px, qreal dpr);
QIcon logoIcon();
// A line icon (24 px grid, 2 px stroke) in one colour, e.g. "gear", "chevr".
QPixmap lineIcon(const QString &name, const QColor &color, int px, qreal dpr);
QIcon lineIconSet(const QString &name, const QColor &color, const QColor &disabled = QColor());

// The style sheet of the dock (set once on #blufoxLiveDock, so it never
// touches the rest of OBS) and of the dialogs (setup, Settings).
QString dockStyleSheet(const ThemeColors &c);
QString dialogStyleSheet(const ThemeColors &c, const QString &rootName);
QString menuStyleSheet(const ThemeColors &c);

// Windows' "Animation effects" off (SPI_GETCLIENTAREAANIMATION) means
// instant changes everywhere.
bool reducedMotion();

// Re-applies a style sheet after a dynamic property changed.
void repolish(QWidget *w);

// Accessible name and tooltip in one go.
void describe(QWidget *w, const QString &name, const QString &tooltip = QString());

} // namespace blufox
