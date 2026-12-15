// SPDX-License-Identifier: GPL-2.0-or-later
#include "theme.hpp"
#include "i18n.hpp"

namespace blufox {

namespace {

Rgb toRgb(const QColor &c)
{
	return Rgb{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
}

QColor toQColor(Rgb c)
{
	return QColor(c.r, c.g, c.b);
}

QColor dotColor(Rgb base, Rgb bg)
{
	return toQColor(ensureContrast(base, bg, 3.0));
}

} // namespace

ThemeColors themeColors(const QPalette &palette)
{
	ThemeColors c;
	const Rgb bg = toRgb(palette.color(QPalette::Window));
	const Rgb text = ensureContrast(toRgb(palette.color(QPalette::WindowText)), bg);
	c.dark = isDark(bg);
	c.background = toQColor(bg);
	c.text = toQColor(text);
	c.muted = toQColor(ensureContrast(mix(text, bg, 0.35), bg));
	c.border = toQColor(mix(text, bg, 0.8));
	c.ember = toQColor(kEmber);
	c.onEmber = toQColor(textOn(kEmber));
	c.ok = dotColor(c.dark ? Rgb{0x5f, 0xd3, 0x8d} : Rgb{0x1a, 0x7f, 0x45}, bg);
	c.warn = dotColor(c.dark ? Rgb{0xf0, 0xb4, 0x3c} : Rgb{0x9a, 0x62, 0x00}, bg);
	c.bad = dotColor(c.dark ? Rgb{0xff, 0x6b, 0x6b} : Rgb{0xc0, 0x25, 0x25}, bg);
	c.idle = dotColor(mix(text, bg, 0.5), bg);
	return c;
}

QColor stateColor(const ThemeColors &c, OutputState state)
{
	switch (state) {
	case OutputState::Live:
		return c.ok;
	case OutputState::Starting:
	case OutputState::Reconnecting:
	case OutputState::Stopping:
		return c.warn;
	case OutputState::Error:
		return c.bad;
	case OutputState::Off:
		break;
	}
	return c.idle;
}

QString stateText(OutputState state)
{
	switch (state) {
	case OutputState::Live:
		return T("State.Live");
	case OutputState::Starting:
		return T("State.Starting");
	case OutputState::Reconnecting:
		return T("State.Reconnecting");
	case OutputState::Stopping:
		return T("State.Stopping");
	case OutputState::Error:
		return T("State.Error");
	case OutputState::Off:
		break;
	}
	return T("State.Off");
}

QIcon platformIcon(Platform p)
{
	switch (p) {
	case Platform::Twitch:
		return QIcon(QStringLiteral(":/blufox/icons/twitch.svg"));
	case Platform::YouTube:
		return QIcon(QStringLiteral(":/blufox/icons/youtube.svg"));
	case Platform::Kick:
		return QIcon(QStringLiteral(":/blufox/icons/kick.svg"));
	case Platform::Custom:
		break;
	}
	return QIcon(QStringLiteral(":/blufox/icons/custom.svg"));
}

QIcon logoIcon()
{
	return QIcon(QStringLiteral(":/blufox/icons/blufox.svg"));
}

void makePrimary(QPushButton *button, const ThemeColors &c)
{
	button->setObjectName(QStringLiteral("blufoxPrimary"));
	const QColor hover = c.ember.lighter(110);
	button->setStyleSheet(
		QStringLiteral(
			"QPushButton#blufoxPrimary { background-color: %1; color: %2; border: 1px solid %1;"
			" border-radius: 4px; padding: 6px 14px; font-weight: 600; }"
			"QPushButton#blufoxPrimary:hover { background-color: %3; }"
			"QPushButton#blufoxPrimary:focus { border: 2px solid %4; }"
			"QPushButton#blufoxPrimary:disabled { background-color: %5; color: %6; border-color: %5; }")
			.arg(c.ember.name(), c.onEmber.name(), hover.name(), c.text.name(), c.border.name(),
			     c.muted.name()));
	button->setDefault(true);
	button->setFocusPolicy(Qt::StrongFocus);
}

void makePlain(QPushButton *button)
{
	button->setObjectName(QString());
	button->setStyleSheet(QString());
	button->setDefault(false);
}

void makeMuted(QWidget *label, const ThemeColors &c)
{
	// A widget style sheet, because OBS themes style labels with a global
	// style sheet that would win over a palette change.
	label->setStyleSheet(QStringLiteral("color: %1;").arg(c.muted.name()));
}

void describe(QWidget *w, const QString &name, const QString &tooltip)
{
	w->setAccessibleName(name);
	w->setToolTip(tooltip.isEmpty() ? name : tooltip);
	if (qobject_cast<QPushButton *>(w))
		w->setFocusPolicy(Qt::StrongFocus);
}

} // namespace blufox
