// SPDX-License-Identifier: GPL-2.0-or-later
// Colours come from the active OBS theme (Yami, Acri, Classic, Rachni, light
// or dark): we read the widget palette that OBS sets and only add the ember
// accent for the logo and the primary button. Text is checked for 4.5:1.
#pragma once

#include "../core/contrast.hpp"
#include "../core/platforms.hpp"
#include "../core/status.hpp"

#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QPushButton>
#include <QString>
#include <QWidget>

namespace blufox {

struct ThemeColors {
	bool dark = true;
	QColor background;
	QColor text;
	QColor muted; // secondary text, at least 4.5:1 on background
	QColor border;
	QColor ember;
	QColor onEmber;
	QColor ok, warn, bad, idle; // status dots, at least 3:1 (non-text contrast)
};

ThemeColors themeColors(const QPalette &palette);

QColor stateColor(const ThemeColors &c, OutputState state);
QString stateText(OutputState state);

QIcon platformIcon(Platform p);
QIcon logoIcon();

// Styles a button as the ember primary button of this dialog or dock.
void makePrimary(QPushButton *button, const ThemeColors &c);
// Undoes makePrimary.
void makePlain(QPushButton *button);
// Gives secondary text its checked colour.
void makeMuted(QWidget *label, const ThemeColors &c);
// Accessible name and tooltip in one go.
void describe(QWidget *w, const QString &name, const QString &tooltip = QString());

} // namespace blufox
