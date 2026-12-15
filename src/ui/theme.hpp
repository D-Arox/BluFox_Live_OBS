// SPDX-License-Identifier: GPL-2.0-or-later
// Colours, type and the style sheets of the dock, setup and Settings.
//
// All neutrals come from the active OBS theme's palette (Yami, Acri, Classic,
// Rachni, light or dark). Only the ember accent (the one primary button), the
// live red and the state colours are ours; every text pair is kept at 4.5:1
// or better, state dots at 3:1. Light OBS themes get darker state colours.
//
// Type: three sizes in the dock. 30 px for the state, 15 px for names and
// buttons, 13 px for sublines, nothing smaller.
#pragma once

#include "../core/contrast.hpp"
#include "../core/platforms.hpp"
#include "../core/status.hpp"

#include <QColor>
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
};

ThemeColors themeColors(const QPalette &palette);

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
