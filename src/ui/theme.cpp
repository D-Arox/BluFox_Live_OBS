// SPDX-License-Identifier: GPL-2.0-or-later
#include "theme.hpp"
#include "i18n.hpp"

#include "../core/brand.hpp"

#include <plugin-support.h>

#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QStyle>

#ifdef _WIN32
#include <windows.h>
#endif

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

QColor readable(Rgb fg, Rgb bg1, Rgb bg2, double ratio = kMinTextContrast)
{
	// Good on both surfaces: the window and the grouped lists on it.
	Rgb out = ensureContrast(fg, bg1, ratio);
	out = ensureContrast(out, bg2, ratio);
	return toQColor(out);
}

QString rgba(const QColor &c, double alpha)
{
	return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha, 0, 'f', 2);
}

QColor withAlpha(Rgb c, double alpha)
{
	QColor q = toQColor(c);
	q.setAlphaF(static_cast<float>(alpha));
	return q;
}

// A colour for a style sheet: #rrggbb, or rgba() when it is see-through.
QString css(const QColor &c)
{
	return c.alpha() == 255 ? c.name() : rgba(c, c.alphaF());
}

// 'top' laid over 'bottom' at 'alpha' (for gradients that fade to a card).
QColor over(Rgb bottom, Rgb top, double alpha)
{
	return toQColor(mix(bottom, top, alpha));
}

// Logical dots per inch for turning pixel sizes into points (96 on Windows
// and most Linux desktops, 72 on macOS).
qreal logicalDpi()
{
	const QScreen *screen = QGuiApplication::primaryScreen();
	const qreal dpi = screen ? screen->logicalDotsPerInchY() : 96.0;
	return dpi > 0.0 ? dpi : 96.0;
}

QString loadedFamily(const char *wanted)
{
	static QHash<QString, bool> found;
	const QString name = QString::fromUtf8(wanted);
	auto it = found.find(name);
	if (it == found.end())
		it = found.insert(name, QFontDatabase::families().contains(name, Qt::CaseInsensitive));
	return it.value() ? name : QString();
}

} // namespace

void loadBrandFonts(const QString &dir)
{
	const QDir fonts(dir);
	for (const QString &file : fonts.entryList({QStringLiteral("*.ttf")}, QDir::Files, QDir::Name)) {
		const int id = QFontDatabase::addApplicationFont(fonts.filePath(file));
		if (id < 0)
			obs_log(LOG_WARNING, "could not load the font %s", file.toUtf8().constData());
	}
}

QFont brandFont(qreal px, int weight, bool display)
{
	QFont f;
	QStringList families;
	const QString wanted = loadedFamily(display ? brand::kDisplayFamily : brand::kFontFamily);
	if (!wanted.isEmpty())
		families << wanted;
	if (display && !loadedFamily(brand::kFontFamily).isEmpty())
		families << QString::fromUtf8(brand::kFontFamily);
	if (!families.isEmpty())
		f.setFamilies(families);
	// QFont keeps whole pixels only; half sizes (12.5 px) go in as points.
	if (qFuzzyCompare(px, qreal(qRound(px))))
		f.setPixelSize(qMax(1, qRound(px)));
	else
		f.setPointSizeF(px * 72.0 / logicalDpi());
	f.setWeight(QFont::Weight(qBound(100, weight, 900)));
	return f;
}

ThemeColors themeColors(const QPalette &palette)
{
	ThemeColors c;
	const Rgb bg = toRgb(palette.color(QPalette::Window));
	c.dark = isDark(bg);
	const Rgb lift = c.dark ? Rgb{0xff, 0xff, 0xff} : Rgb{0x00, 0x00, 0x00};
	const Rgb deep = c.dark ? Rgb{0x00, 0x00, 0x00} : Rgb{0xff, 0xff, 0xff};
	// On OBS's Yami these land on the boards' values: #272a33 rows,
	// #30333e raised, #3a3e4a lines, #3a3e4b buttons with #4c5161 borders.
	const Rgb base = mix(bg, lift, c.dark ? 0.045 : 0.035);
	c.background = toQColor(bg);
	c.base = toQColor(base);
	c.raised = toQColor(mix(bg, lift, c.dark ? 0.075 : 0.06));
	c.line = toQColor(mix(bg, lift, c.dark ? 0.12 : 0.12));
	c.button = toQColor(mix(bg, lift, c.dark ? 0.12 : 0.07));
	c.buttonBorder = toQColor(mix(bg, lift, c.dark ? 0.2 : 0.25));
	c.field = toQColor(mix(bg, deep, c.dark ? 0.25 : 0.6));
	c.menu = toQColor(mix(bg, lift, c.dark ? 0.07 : 0.0));

	const Rgb text = ensureContrast(toRgb(palette.color(QPalette::WindowText)), bg, 7.0);
	c.text = toQColor(text);
	c.text2 = readable(mix(text, bg, 0.25), bg, base);
	c.text3 = readable(mix(text, bg, 0.38), bg, base);

	c.ember = toQColor(kEmber);
	c.onEmber = QColor(0x1a, 0x0b, 0x05);
	c.emberText = readable(c.dark ? Rgb{0xff, 0x9a, 0x6b} : Rgb{0xb4, 0x3c, 0x12}, bg, base);
	c.focus = c.dark ? QColor(0xff, 0x9a, 0x6b) : QColor(0xb4, 0x3c, 0x12);

	c.ok = readable(c.dark ? Rgb{0x5f, 0xd3, 0x8d} : Rgb{0x1a, 0x7f, 0x45}, bg, base);
	c.warn = readable(c.dark ? Rgb{0xf0, 0xb4, 0x3c} : Rgb{0x8a, 0x58, 0x00}, bg, base);
	c.bad = readable(c.dark ? Rgb{0xff, 0x8a, 0x8a} : Rgb{0xb4, 0x1f, 0x1f}, bg, base);
	c.info = readable(c.dark ? Rgb{0x8a, 0xb4, 0xf8} : Rgb{0x1f, 0x5f, 0xc4}, bg, base);
	c.idle = toQColor(ensureContrast(mix(text, bg, 0.5), bg, 3.0));

	c.live = QColor(0xb8, 0x20, 0x2f);
	c.onLive = QColor(0xff, 0xff, 0xff);
	c.liveSub = QColor(0xff, 0xe1, 0xe4);
	c.danger = QColor(0xd9, 0x36, 0x3e);
	c.onDanger = QColor(0xff, 0xff, 0xff);

	c.overlay = c.menu;
	c.lineDefault = c.buttonBorder;
	c.lineStrong = c.buttonBorder;
	c.hover = c.raised;
	c.liveRed = QColor(0xff, 0x3b, 0x4a);
	c.liveText = c.dark ? QColor(0xff, 0x6b, 0x75) : c.bad;
	c.liveTime = c.dark ? QColor(0xff, 0xb3, 0xb8) : c.bad;
	c.switchOff = c.dark ? QColor(0x4a, 0x4f, 0x5e) : c.buttonBorder;
	c.switchKnobOff = QColor(0xff, 0xff, 0xff);
	return c;
}

ThemeColors brandColors()
{
	using namespace brand;
	ThemeColors c;
	c.brand = true;
	c.dark = true;
	c.background = toQColor(kPage);
	c.base = toQColor(kSurface);
	c.raised = toQColor(kRaised);
	c.overlay = toQColor(kOverlay);
	c.line = withAlpha(kHairline, kBorderSubtle);
	c.lineDefault = withAlpha(kHairline, kBorderDefault);
	c.lineStrong = withAlpha(kHairline, kBorderStrong);
	c.hover = withAlpha(kHairline, kHover);
	c.button = toQColor(kSurface);
	c.buttonBorder = c.lineDefault;
	c.field = withAlpha(kPage, kInset);
	c.menu = toQColor(kRaised);

	c.text = toQColor(kText1);
	c.text2 = toQColor(kText2);
	c.text3 = toQColor(kText3);
	c.ember = toQColor(kCoral);
	c.onEmber = toQColor(kOnCoral);
	c.emberText = toQColor(kCoral);
	c.focus = toQColor(kFocus);

	c.ok = toQColor(kGreen);
	c.warn = toQColor(kAmber);
	c.bad = toQColor(kRedText);
	c.info = toQColor(kBlue);
	c.idle = toQColor(kIdle);

	c.live = QColor(0xb8, 0x20, 0x2f);
	c.onLive = QColor(0xff, 0xff, 0xff);
	c.liveSub = QColor(0xff, 0xe1, 0xe4);
	c.danger = QColor(0xd9, 0x36, 0x3e);
	c.onDanger = QColor(0xff, 0xff, 0xff);
	c.liveRed = toQColor(kLiveRed);
	c.liveText = toQColor(kLiveText);
	c.liveTime = toQColor(kLiveTime);

	c.switchOff = toQColor(kRaised);
	c.switchRing = toQColor(kText3);
	c.switchKnobOff = toQColor(kText3);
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

QPixmap platformTile(Platform p, int px, qreal dpr)
{
	const QSize size = QSize(px, px) * dpr;
	QPixmap pixmap = platformIcon(p).pixmap(size);
	if (pixmap.size() != size)
		pixmap = pixmap.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	pixmap.setDevicePixelRatio(dpr);
	return pixmap;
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

QPixmap foxMark(int px, qreal dpr)
{
	static const QPixmap source(QStringLiteral(":/blufox/icons/fox.png"));
	QPixmap out = source.scaled(QSize(px, px) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	out.setDevicePixelRatio(dpr);
	return out;
}

QIcon logoIcon()
{
	return QIcon(QStringLiteral(":/blufox/icons/fox.png"));
}

QPixmap lineIcon(const QString &name, const QColor &color, int px, qreal dpr)
{
	static QHash<QString, QByteArray> cache;
	auto it = cache.find(name);
	if (it == cache.end()) {
		QFile f(QStringLiteral(":/blufox/icons/line-%1.svg").arg(name));
		it = cache.insert(name, f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray());
	}
	const int device = qMax(1, qRound(px * dpr));
	QByteArray svg = it.value();
	svg.replace("currentColor", color.name().toLatin1());
	svg.replace("width=\"24\" height=\"24\"", QStringLiteral("width=\"%1\" height=\"%1\"").arg(device).toLatin1());
	QPixmap pixmap;
	// Rendered by Qt's SVG image plugin, which OBS ships; no extra library.
	if (!pixmap.loadFromData(svg, "SVG")) {
		pixmap = QPixmap(device, device);
		pixmap.fill(Qt::transparent);
	}
	pixmap.setDevicePixelRatio(dpr);
	return pixmap;
}

QIcon lineIconSet(const QString &name, const QColor &color, const QColor &disabled)
{
	QIcon icon;
	for (const int px : {16, 20, 24, 32}) {
		for (const qreal dpr : {1.0, 2.0}) {
			icon.addPixmap(lineIcon(name, color, px, dpr), QIcon::Normal);
			if (disabled.isValid())
				icon.addPixmap(lineIcon(name, disabled, px, dpr), QIcon::Disabled);
		}
	}
	return icon;
}

namespace {

// Rules shared by the dock and the dialogs. '%R' is the root object name.
QString sharedRules()
{
	QString s = QStringLiteral(R"(
%R QLabel { background: transparent; }
%R QPushButton[kind] { border-radius: 8px; padding: 0 16px; margin: 0; font-size: 14px; font-weight: 600; }
%R QPushButton[kind="primary"] { background: @ember; color: @onEmber; border: 1px solid @ember; font-size: 15px; font-weight: 700; padding: 0 22px; }
%R QPushButton[kind="primary"]:hover { background: @emberHover; border-color: @emberHover; }
%R QPushButton[kind="primary"]:pressed { background: @emberPressed; border-color: @emberPressed; }
%R QPushButton[kind="primary"]:disabled { background: @base; color: @t3; border: 1px solid @line; }
%R QPushButton[kind="secondary"] { background: @button; color: @t; border: 1px solid @buttonBorder; }
%R QPushButton[kind="secondary"]:hover { background: @raisedButton; }
%R QPushButton[kind="secondary"]:pressed { background: @base; }
%R QPushButton[kind="quiet"] { background: transparent; color: @t2; border: 1px solid transparent; padding: 0 12px; }
%R QPushButton[kind="quiet"]:hover { background: @raised; color: @t; }
%R QPushButton[kind="quiet"][tone="text"] { color: @t; }
%R QPushButton[kind="quiet"][tone="bad"] { color: @bad; }
%R QPushButton[kind="quiet"][tone="ember"] { color: @emberText; }
%R QPushButton[kind="danger"] { background: @danger; color: @onDanger; border: 1px solid @danger; font-size: 15px; font-weight: 700; }
%R QPushButton[kind="danger"][h="34"] { font-size: 14px; }
%R QPushButton[kind="danger"]:hover { background: @dangerHover; }
%R QPushButton[kind="end"] { background: transparent; color: @bad; border: 2px solid @bad; font-size: 15px; font-weight: 700; }
%R QPushButton[kind="end"]:hover { background: @badTint; }
%R QPushButton[kind="clipped"] { background: @okTint; color: @ok; border: 1px solid @ok; font-weight: 700; }
%R QPushButton[kind="link"] { background: transparent; border: 0; padding: 0; color: @emberText; font-size: 14px; font-weight: 600; text-decoration: underline; text-align: left; }
%R QPushButton[h="48"] { height: 46px; min-height: 46px; max-height: 48px; }
%R QPushButton[h="46"] { height: 42px; min-height: 42px; max-height: 46px; }
%R QPushButton[h="44"] { height: 40px; min-height: 40px; max-height: 44px; }
%R QPushButton[h="42"] { height: 38px; min-height: 38px; max-height: 42px; }
%R QPushButton[h="40"] { height: 36px; min-height: 36px; max-height: 40px; }
%R QPushButton[h="38"] { height: 34px; min-height: 34px; max-height: 38px; }
%R QPushButton[h="36"] { height: 32px; min-height: 32px; max-height: 36px; }
%R QPushButton[h="34"] { height: 30px; min-height: 30px; max-height: 34px; padding: 0 14px; }
%R QPushButton[h="32"] { height: 28px; min-height: 28px; max-height: 32px; padding: 0 12px; font-size: 14px; }
%R QAbstractButton { outline: none; }
%R QPushButton[kind][keyFocus="true"] { border: 2px solid @focus; }
%R QPushButton[kind="link"][keyFocus="true"] { border: 0; background: @raised; }
%R QToolButton:focus { border: 2px solid @focus; }

%R QFrame#platformList, %R QFrame#card, %R QFrame#detailsPanel, %R QFrame#groupBody, %R QFrame#advBody { background: @base; border-radius: 10px; border: 0; }
%R QFrame#platformRow { background: transparent; border: 0; border-bottom: 1px solid @line; }
%R QFrame#platformRow[last="true"] { border-bottom: 0; }
%R QFrame#platformRow[confirm="true"] { background: @badTint; }
%R QLabel#platformName { font-size: 15px; font-weight: 600; color: @t; }
%R QLabel#platformSub { font-size: 13px; color: @t3; }
%R QLabel#platformSub[tone="warn"] { color: @warn; font-weight: 600; }
%R QLabel#platformSub[tone="bad"] { color: @bad; font-weight: 600; }
%R QLabel#statusWord { font-size: 14px; font-weight: 700; }
%R QLabel#statusWord[tone="ok"] { color: @ok; }
%R QLabel#statusWord[tone="warn"] { color: @warn; }
%R QLabel#statusWord[tone="bad"] { color: @bad; }
%R QLabel#statusWord[tone="idle"] { color: @t3; }
%R QLabel#switchLabel { font-size: 13px; color: @t2; }

%R QFrame#notice { border-radius: 10px; }
%R QFrame#notice[kind="warn"] { background: @warnTint; border: 1px solid @warn; }
%R QFrame#notice[kind="info"] { background: @infoTint; border: 1px solid @info; }
%R QFrame#notice[kind="ok"] { background: @okTint; border: 1px solid @ok; }
%R QLabel#noticeTitle { font-size: 15px; font-weight: 700; color: @t; }
%R QLabel#noticeText { font-size: 13px; color: @t2; }

%R QToolButton#disclosure { background: transparent; border: 0; color: @t2; font-size: 14px; font-weight: 600; padding: 0 4px; min-height: 36px; text-align: left; }
%R QToolButton#disclosure:hover { color: @t; }
%R QLabel#detailKey { font-size: 13px; color: @t2; }
%R QLabel#detailValue { font-size: 13px; font-weight: 600; color: @t; }
%R QProgressBar#meter { background: @line; border: 0; border-radius: 3px; max-height: 6px; min-height: 6px; }
%R QProgressBar#meter::chunk { background: @ok; border-radius: 3px; }
%R QProgressBar#meter[tone="ember"] { max-height: 8px; min-height: 8px; border-radius: 4px; }
%R QProgressBar#meter[tone="ember"]::chunk { background: @ember; border-radius: 4px; }
%R QProgressBar#meter[tone="warn"]::chunk { background: @warn; }
%R QLabel#muted { color: @t3; font-size: 13px; }
%R QLabel#body { color: @t2; font-size: 13px; }
%R QLabel#cardTitle { font-size: 15px; font-weight: 700; color: @t; }
)");
	return s;
}

QString fill(QString s, const ThemeColors &c, const QString &root)
{
	s.replace(QStringLiteral("%R"), root);
	const bool b = c.brand;
	const QColor raidTint = b ? over(brand::kSurface, brand::kPurple, 0.20) : QColor(145, 70, 255, 51);
	const QColor raidEnd = b ? over(brand::kSurface, brand::kCoral, 0.13) : c.ember;
	const QList<QPair<QString, QString>> tokens = {
		{QStringLiteral("@liveTint"), c.dark ? QStringLiteral("rgba(255,59,74,0.12)") : rgba(c.bad, 0.10)},
		{QStringLiteral("@liveText"), css(c.liveText)},
		{QStringLiteral("@liveTime"), css(c.liveTime)},
		{QStringLiteral("@liveRed"), css(c.liveRed)},
		{QStringLiteral("@slimTime"), b ? toQColor(brand::kSlimTime).name() : css(c.liveText)},
		{QStringLiteral("@raidTint"), b ? raidTint.name() : rgba(raidTint, 0.20)},
		{QStringLiteral("@raidEnd"), b ? raidEnd.name() : rgba(c.ember, 0.12)},
		{QStringLiteral("@raidLine"), QStringLiteral("rgba(145,70,255,0.40)")},
		{QStringLiteral("@raidText"), c.dark ? QStringLiteral("#c9a6ff") : QStringLiteral("#6a2fd6")},
		{QStringLiteral("@previewBlue"), c.dark ? QStringLiteral("#6aa8ff") : c.info.name()},
		{QStringLiteral("@badLine"), b ? rgba(toQColor(brand::kRed), 0.33) : rgba(c.bad, 0.40)},
		{QStringLiteral("@emberHover"), (b ? toQColor(brand::kCoralHover) : c.ember.lighter(108)).name()},
		{QStringLiteral("@emberPressed"), c.ember.darker(112).name()},
		{QStringLiteral("@emberWash"),
		 b ? over(brand::kSurface, brand::kCoral, brand::kCoralWash).name() : rgba(c.ember, 0.12)},
		{QStringLiteral("@emberTint"), rgba(c.ember, b ? brand::kCoralSoft : 0.12)},
		{QStringLiteral("@emberLine"), rgba(c.ember, b ? brand::kCoralLine : 0.36)},
		{QStringLiteral("@emberRing"), rgba(c.ember, b ? brand::kCoralRing : 0.36)},
		{QStringLiteral("@emberText"), c.emberText.name()},
		{QStringLiteral("@ember"), c.ember.name()},
		{QStringLiteral("@onEmber"), c.onEmber.name()},
		{QStringLiteral("@raisedButton"),
		 b ? css(c.hover) : (c.dark ? c.button.lighter(118) : c.button.darker(106)).name()},
		{QStringLiteral("@buttonBorder"), css(c.buttonBorder)},
		{QStringLiteral("@button"), css(c.button)},
		{QStringLiteral("@raised"), css(c.raised)},
		{QStringLiteral("@overlay"), css(c.overlay)},
		{QStringLiteral("@hover"), css(c.hover)},
		{QStringLiteral("@base"), css(c.base)},
		{QStringLiteral("@lineDefault"), css(c.lineDefault)},
		{QStringLiteral("@lineStrong"), css(c.lineStrong)},
		{QStringLiteral("@line"), css(c.line)},
		{QStringLiteral("@inset"), css(c.field)},
		{QStringLiteral("@field"), css(c.field)},
		{QStringLiteral("@menu"), css(c.menu)},
		{QStringLiteral("@frame"), b ? QStringLiteral("#2c3343") : css(c.buttonBorder)},
		{QStringLiteral("@bg"), c.background.name()},
		{QStringLiteral("@footer"), (c.dark ? c.background.darker(112) : c.background.darker(103)).name()},
		{QStringLiteral("@chatText"), b ? toQColor(brand::kChatText).name() : c.text.name()},
		{QStringLiteral("@idle"), c.idle.name()},
		{QStringLiteral("@t3"), c.text3.name()},
		{QStringLiteral("@t2"), c.text2.name()},
		{QStringLiteral("@t"), c.text.name()},
		{QStringLiteral("@focus"), c.focus.name()},
		{QStringLiteral("@okTint"), rgba(c.ok, 0.12)},
		{QStringLiteral("@warnTint"), rgba(c.warn, b ? 0.12 : 0.10)},
		{QStringLiteral("@infoTint"), rgba(c.info, 0.10)},
		{QStringLiteral("@badTint"), rgba(c.bad, 0.10)},
		{QStringLiteral("@ok"), c.ok.name()},
		{QStringLiteral("@warn"), c.warn.name()},
		{QStringLiteral("@bad"), c.bad.name()},
		{QStringLiteral("@info"), c.info.name()},
		{QStringLiteral("@dangerHover"), c.danger.lighter(110).name()},
		{QStringLiteral("@danger"), c.danger.name()},
		{QStringLiteral("@onDanger"), c.onDanger.name()},
		{QStringLiteral("@liveMore"), QStringLiteral("rgba(255,255,255,0.12)")},
		{QStringLiteral("@liveSub"), c.liveSub.name()},
		{QStringLiteral("@live"), c.live.name()},
		{QStringLiteral("@onLive"), c.onLive.name()},
		{QStringLiteral("@scrim"),
		 b ? QStringLiteral("rgba(4,6,13,0.70)")
		   : (c.dark ? QStringLiteral("rgba(10,11,15,0.72)") : QStringLiteral("rgba(20,22,28,0.45)"))},
		{QStringLiteral("@font"), QStringLiteral("\"%1\"").arg(QString::fromUtf8(brand::kFontFamily))},
		{QStringLiteral("@display"), QStringLiteral("\"%1\"").arg(QString::fromUtf8(brand::kDisplayFamily))},
	};
	for (const auto &t : tokens)
		s.replace(t.first, t.second);
	// A style sheet's pixel sizes are whole pixels in Qt; the boards' half
	// sizes (12.5 px) go in as points so they are not cut down to 12.
	static const QRegularExpression half(QStringLiteral("font-size:\\s*([0-9]+\\.[0-9]+)px"));
	const qreal dpi = logicalDpi();
	QRegularExpressionMatch m;
	qsizetype from = 0;
	while ((m = half.match(s, from)).hasMatch()) {
		const QString pt =
			QStringLiteral("font-size: %1pt").arg(m.captured(1).toDouble() * 72.0 / dpi, 0, 'f', 3);
		s.replace(m.capturedStart(), m.capturedLength(), pt);
		from = m.capturedStart() + pt.size();
	}
	return s;
}

} // namespace

QString dockStyleSheet(const ThemeColors &c)
{
	// The dock's own look (brandColors()): the boards' sizes, radii and type.
	// Font sizes are logical pixels; half sizes are kept (see fill()).
	QString s = sharedRules() + QStringLiteral(R"(
%R { background: @bg; }
%R, %R QWidget { font-family: @font; }
%R QLabel, %R QAbstractButton, %R QLineEdit, %R QComboBox, %R QAbstractSpinBox, %R QTextBrowser { font-size: 13px; }
%R QFrame { background: transparent; border: 0; }
%R QPushButton { margin: 0; padding: 0; min-height: 0; }
%R QToolButton { margin: 0; padding: 0; }
%R QScrollArea, %R QScrollArea > QWidget > QWidget#scrollContent { background: transparent; border: 0; }
%R QAbstractScrollArea > QWidget#qt_scrollarea_viewport { background: transparent; }
%R QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 1px 2px 0; border: 0; }
%R QScrollBar::handle:vertical { background: @lineStrong; border-radius: 3px; min-height: 32px; }
%R QScrollBar::handle:vertical:hover { background: @t3; }
%R QScrollBar::add-line:vertical, %R QScrollBar::sub-line:vertical { height: 0; border: 0; background: transparent; }
%R QScrollBar::add-page:vertical, %R QScrollBar::sub-page:vertical { background: transparent; }

%R QPushButton[kind] { border-radius: 9px; padding: 0 12px; font-size: 13.5px; font-weight: 600; }
%R QPushButton[kind="primary"] { background: @ember; color: @onEmber; border: 1px solid @ember; font-size: 13.5px; font-weight: 700; padding: 0 14px; }
%R QPushButton[kind="primary"][h="48"] { font-size: 15px; }
%R QPushButton[kind="primary"][h="44"] { font-size: 14px; }
%R QPushButton[kind="primary"]:hover { background: @emberHover; border-color: @emberHover; }
%R QPushButton[kind="primary"]:pressed { background: @emberPressed; border-color: @emberPressed; }
%R QPushButton[kind="primary"]:disabled { background: @raised; color: @t3; border: 1px solid @line; }
%R QPushButton[kind="secondary"] { background: @base; color: @t; border: 1px solid @line; border-radius: 10px; font-size: 13px; }
%R QPushButton[kind="secondary"]:hover { background: @raised; }
%R QPushButton[kind="secondary"]:pressed { background: @base; }
%R QPushButton[kind="secondary"]:disabled { color: @t3; }
%R QPushButton[kind="quiet"] { background: transparent; color: @t2; border: 1px solid transparent; padding: 0 12px; }
%R QPushButton[kind="quiet"]:hover { background: @hover; color: @t; }
%R QPushButton[kind="quiet"]:disabled { color: @t3; }
%R QPushButton[kind="danger"] { font-size: 14px; font-weight: 700; border-radius: 10px; }
%R QPushButton[kind="endQuiet"] { background: transparent; color: @bad; border: 1px solid @badLine; border-radius: 10px; font-size: 13px; font-weight: 600; padding: 0 16px; }
%R QPushButton[kind="endQuiet"]:hover { background: @badTint; }
%R QPushButton[kind="endQuiet"][keyFocus="true"] { border: 2px solid @focus; }
%R QPushButton[kind][compact="true"] { padding: 0 8px; font-size: 12.5px; }
%R QPushButton[kind="secondary"][current="true"] { background: @emberTint; color: @ember; border: 1px solid @emberRing; }
%R QPushButton[kind][keyFocus="true"] { border: 2px solid @focus; }
%R QToolButton:focus { border: 2px solid @focus; }

%R QFrame#statusBand { background: @base; border: 0; }
%R QFrame#statusBand[live="true"] { background: @live; }
%R QLabel#bandTop { font-size: 13px; font-weight: 600; color: @t2; }
%R QFrame#statusBand[live="true"] QLabel#bandTop { color: @onLive; font-weight: 700; }
%R QLabel#bandRight { font-size: 13px; font-weight: 600; color: @t2; }
%R QFrame#statusBand[live="true"] QLabel#bandRight { color: @onLive; }
%R QLabel#bigState { font-size: 30px; font-weight: 700; color: @t; }
%R QFrame#statusBand[live="true"] QLabel#bigState { color: @onLive; }
%R QLabel#bandSub { font-size: 13px; color: @t2; }
%R QFrame#statusBand[live="true"] QLabel#bandSub { color: @liveSub; }
%R QToolButton#more { background: transparent; border: 2px solid transparent; border-radius: 8px; min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px; }
%R QToolButton#more::menu-indicator { image: none; width: 0; }
%R QToolButton#more:hover { background: @hover; }
%R QToolButton#more[keyFocus="true"] { border: 2px solid @focus; }

%R QWidget#scrim { background: @scrim; }
%R QFrame#sheet { background: @raised; border: 1px solid @lineDefault; border-radius: 14px; }
%R QLabel#sheetTitle { font-family: @display; font-size: 18px; font-weight: 700; color: @t; }
%R QLabel#sheetText { font-size: 13px; color: @t2; }

%R QLabel#chatNote { font-size: 12px; color: @t3; border: 0; border-bottom: 1px solid @line; padding: 8px 14px; }
%R QFrame#chatHead { border: 0; border-bottom: 1px solid @line; }
%R QLabel#chatHeadTitle { font-size: 14px; font-weight: 700; color: @t; }
%R QLabel#chatHeadNote { font-size: 12px; color: @t3; }
%R QTextBrowser#chatList { background: transparent; border: 0; color: @t; font-size: 13px; }
%R QPushButton#newPill { background: @raised; color: @t; border: 1px solid @lineDefault; border-radius: 16px; min-height: 32px; padding: 0 14px; font-size: 12.5px; font-weight: 600; }
%R QPushButton#newPill:focus { border: 2px solid @focus; }
%R QLabel#emptyTitle { font-size: 13px; font-weight: 600; color: @t; }
%R QLabel#emptyTitleLarge { font-size: 14px; font-weight: 600; color: @t; }
%R QLabel#emptyText { font-size: 12px; color: @t3; }
%R QFrame#wideColumn { border: 0; border-right: 1px solid @line; }
%R QFrame#pinnedBar { background: @bg; border: 0; border-top: 1px solid @line; }
%R QLabel#feedback { font-size: 12px; color: @t2; }

%R QFrame#dockHeader { background: @bg; border: 0; border-bottom: 1px solid @line; }
%R QLabel#brand { font-size: 14px; font-weight: 700; color: @t; }
%R QLabel#livePill { background: @live; color: @onLive; border-radius: 9px; padding: 0 8px; min-height: 18px; max-height: 18px; font-size: 12px; font-weight: 700; }
%R QLabel#headerName { font-size: 12.5px; color: @t2; }
%R QFrame#rail { background: @bg; border: 0; border-right: 1px solid @line; }
%R QPushButton#railItem { background: transparent; color: @t2; border: 0; border-radius: 8px; height: 36px; min-height: 36px; max-height: 36px; margin: 0; padding: 0 0 0 10px; text-align: left; font-size: 13.5px; font-weight: 500; }
%R QPushButton#railItem:hover { background: @hover; color: @t; }
%R QPushButton#railItem:checked { background: @emberTint; color: @ember; font-weight: 600; }
%R QPushButton#railItem[quiet="true"] { color: @t3; font-size: 12.5px; }
%R QPushButton#railItem[keyFocus="true"] { border: 2px solid @focus; padding-left: 8px; }
%R QLabel#railBadge { background: @ember; color: #ffffff; border-radius: 8px; min-width: 16px; min-height: 16px; max-height: 16px; padding: 0 4px; font-size: 10.5px; font-weight: 700; }
%R QLabel#hint { font-size: 11.5px; color: @t3; }
%R QFrame#checkRow, %R QFrame#sceneRow { background: @base; border-radius: 10px; border: 0; }
%R QLabel#checkTitle, %R QLabel#sceneName { font-size: 13px; font-weight: 600; color: @t; }
%R QLabel#checkText { font-size: 11.5px; color: @t3; }
%R QLabel#pill { border-radius: 10px; padding: 0 8px; min-height: 20px; max-height: 20px; font-size: 12px; font-weight: 600; }
%R QLabel#pill[tone="ok"] { background: @okTint; color: @ok; }
%R QLabel#pill[tone="warn"] { background: @warnTint; color: @warn; }
%R QLabel#platformName { font-size: 13px; font-weight: 600; color: @t; }
%R QLabel#platformSub { font-size: 11.5px; color: @t3; }
%R QLabel#platformSub[tone="ok"] { color: @ok; font-weight: 600; }
%R QLabel#statusWord { font-size: 12px; font-weight: 600; }
%R QLabel#noticeTitle { font-size: 13px; font-weight: 600; color: @t; }
%R QLabel#noticeText { font-size: 12px; color: @t2; }
%R QFrame#notice { border-radius: 12px; }
%R QToolButton#disclosure { font-size: 12.5px; color: @t2; min-height: 32px; }
%R QLabel#detailKey { font-size: 12px; color: @t3; }
%R QLabel#detailValue { font-size: 12px; font-weight: 600; color: @t; }
%R QLabel#muted { color: @t3; font-size: 12px; }
%R QLabel#body { color: @t2; font-size: 12.5px; }
%R QLabel#cardTitle { font-size: 13.5px; font-weight: 600; color: @t; }
%R QLabel#switchLabel { font-size: 12px; color: @t2; }
%R QFrame#eventLine { background: @emberTint; border: 1px solid @emberLine; border-radius: 10px; }
%R QLabel#eventText { font-size: 12.5px; color: @t; }
%R QLabel#eventTime { font-size: 11.5px; color: @t3; }

)") + QStringLiteral(R"(
%R QLabel#statusPill { background: transparent; color: @t2; border-radius: 12px; padding: 0 9px; min-height: 24px; max-height: 24px; font-size: 12px; font-weight: 600; }
%R QLabel#statusPill[live="true"] { background: @liveTint; color: @liveText; font-weight: 700; }
%R QLabel#headerViewers { font-size: 12.5px; color: @t; font-weight: 600; }
%R QToolButton#iconButton { background: transparent; border: 2px solid transparent; border-radius: 8px; }
%R QToolButton#iconButton:hover { background: @hover; }
%R QToolButton#iconButton:checked { background: @emberTint; }
%R QToolButton#iconButton:disabled { background: transparent; }
%R QFrame#chatModes { background: transparent; border: 0; border-bottom: 1px solid @line; }
%R QFrame#composer { background: transparent; border: 0; }
%R QLabel#chatStatus { font-size: 12px; color: @t3; }
%R QLabel#chatStatus[problem="true"] { color: @warn; }
%R QToolButton#sendButton { background: @ember; border: 2px solid transparent; border-radius: 9px; }
%R QToolButton#sendButton:hover { background: @emberHover; }
%R QToolButton#sendButton:disabled { background: @raised; }
%R QToolButton#sendButton:focus { border: 2px solid @focus; }
%R QFrame#modBar { background: @raised; border: 1px solid @lineDefault; border-radius: 9px; }
%R QToolButton#iconButton[keyFocus="true"] { border: 2px solid @focus; }
%R QFrame#dockTabs { background: @bg; border: 0; border-bottom: 1px solid @line; }
%R QPushButton#dockTab { background: transparent; color: @t2; border: 1px solid transparent; border-radius: 8px; min-height: 28px; max-height: 28px; padding: 0 6px; font-size: 12.5px; font-weight: 500; }
%R QPushButton#dockTab:hover { color: @t; background: @hover; }
%R QPushButton#dockTab:checked { background: @raised; color: @t; border: 1px solid @line; font-weight: 600; }
%R QPushButton#dockTab[keyFocus="true"] { border: 2px solid @focus; }
%R QLabel#tabText { color: @t2; font-size: 12.5px; font-weight: 500; }
%R QLabel#tabText[current="true"] { color: @t; font-weight: 600; }
%R QLabel#tabBadge { background: @ember; color: #ffffff; border-radius: 8px; min-width: 17px; min-height: 17px; max-height: 17px; padding: 0 5px; font-size: 10.5px; font-weight: 700; }
%R QLabel#sectionLabel { font-size: 12px; font-weight: 600; color: @t3; }
%R QPushButton#sectionLink { background: transparent; border: 0; padding: 0 2px; color: @ember; font-size: 12px; font-weight: 600; }
%R QPushButton#sectionLink:hover { text-decoration: underline; }
%R QPushButton#sectionLink[keyFocus="true"] { background: @raised; border-radius: 4px; }
%R QLabel#pageTitle { font-family: @display; font-size: 20px; font-weight: 700; color: @t; }
%R QLabel#pageTitle[size="sheet"] { font-size: 18px; }
%R QLabel#pageNote { font-size: 12.5px; color: @t3; }
%R QFrame#card, %R QFrame#platformList, %R QFrame#checkCard, %R QFrame#detailsPanel { background: @base; border: 1px solid @line; border-radius: 12px; }
%R QFrame#checkCard QFrame#checkRow { background: transparent; border-radius: 0; }
%R QFrame#platformRow { background: transparent; border: 0; border-bottom: 0; }
%R QFrame#infoLine { background: @base; border: 1px solid @line; border-radius: 12px; }
%R QLabel#infoTitle { font-size: 13.5px; font-weight: 600; color: @t; }
%R QLabel#infoMeta { font-size: 12px; color: @t3; }
%R QFrame#eventRow { background: transparent; border: 0; }
%R QLabel#eventTitle { font-size: 13px; font-weight: 600; color: @t; }
%R QLabel#eventDetail { font-size: 11.5px; color: @t3; }
%R QLabel#eventWhen { font-size: 11.5px; color: @t3; }
%R QFrame#momentRow { background: @base; border: 1px solid @line; border-radius: 10px; }
%R QFrame#statCard { background: @base; border: 1px solid @line; border-radius: 12px; }
%R QLabel#statValue { font-family: @display; font-size: 22px; font-weight: 700; color: @t; }
%R QLabel#statLabel { font-size: 12px; color: @t3; }
%R QPushButton#pill { background: @raised; color: @t2; border: 1px solid @lineDefault; border-radius: 11px; min-height: 20px; max-height: 20px; padding: 0 8px; font-size: 12px; font-weight: 600; }
%R QPushButton#pill:hover { color: @t; }
%R QPushButton#pill:checked { background: @emberTint; color: @ember; }
%R QPushButton#pill[keyFocus="true"] { border: 2px solid @focus; }
%R QPushButton#segment { background: transparent; color: @t2; border: 1px solid transparent; border-radius: 8px; min-height: 28px; max-height: 30px; padding: 0 8px; font-size: 12px; font-weight: 600; }
%R QPushButton#segment:hover { color: @t; }
%R QPushButton#segment:checked { background: @raised; color: @t; border: 1px solid @line; }
%R QPushButton#segment[tinted="true"] { background: @base; border: 1px solid @line; }
%R QPushButton#segment[tinted="true"]:checked { background: @emberTint; color: @ember; border: 1px solid @emberRing; }
%R QPushButton#segment[keyFocus="true"] { border: 2px solid @focus; }
%R QFrame#momentCard { background: qlineargradient(x1:0, y1:0, x2:0.34, y2:1, stop:0 @raidTint, stop:1 @raidEnd); border: 1px solid @raidLine; border-radius: 14px; }
%R QLabel#momentKicker { font-size: 12px; font-weight: 700; color: @raidText; }
%R QLabel#momentTitle { font-family: @display; font-size: 18px; font-weight: 700; color: @t; }
%R QLabel#momentText { font-size: 12.5px; color: @t2; }
%R QFrame#momentCard QPushButton[kind] { font-size: 12.5px; border-radius: 9px; }
%R QFrame#momentCard QPushButton[kind="primary"] { color: #ffffff; }
%R QFrame#momentCard QPushButton[kind="secondary"] { background: @raised; border: 1px solid @line; }
%R QFrame#momentCard QPushButton[kind="secondary"]:hover { background: @overlay; }
%R QFrame#momentCard QPushButton[kind="secondary"][on="true"] { background: @emberTint; color: @ember; border-color: @emberLine; }
%R QFrame#queueCard { background: @base; border: 1px solid @line; border-radius: 12px; }
%R QFrame#queueCard[playing="true"] { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @emberWash, stop:1 @base); border: 1px solid @emberLine; }
%R QLabel#queueState { font-size: 12px; font-weight: 700; color: @t2; }
%R QLabel#queueState[playing="true"] { color: @ember; }
%R QLabel#queueWaiting { font-size: 12px; color: @t3; }
%R QLabel#queueLabel { font-size: 14px; font-weight: 600; color: @t; }
%R QProgressBar#meter { background: @inset; border: 0; border-radius: 2px; max-height: 4px; min-height: 4px; }
%R QProgressBar#meter::chunk { background: @ok; border-radius: 2px; }
%R QProgressBar#meter[tone="ember"] { max-height: 4px; min-height: 4px; border-radius: 2px; }
%R QProgressBar#meter[tone="ember"]::chunk { background: @ember; border-radius: 2px; }
%R QFrame#overlayRow, %R QFrame#settingsRow { background: transparent; border: 0; border-top: 1px solid @line; }
%R QFrame#overlayRow { border-top: 0; }
%R QFrame#overlayRow[first="true"], %R QFrame#settingsRow[first="true"] { border-top: 0; }
%R QLabel#overlayName { font-size: 13px; font-weight: 500; color: @t; }
%R QLabel#settingsLabel { font-size: 13px; color: @t; }
%R QLabel#previewLabel { font-size: 11.5px; font-weight: 700; color: @previewBlue; }
%R QLabel#programLabel { font-size: 11.5px; font-weight: 700; color: @ember; }
%R QComboBox#dockCombo, %R QDoubleSpinBox#dockSpin, %R QLineEdit#dockField { background: @inset; color: @t; border: 1px solid @lineDefault; border-radius: 9px; min-height: 36px; padding: 0 10px; font-size: 13.5px; selection-background-color: @ember; selection-color: @onEmber; }
%R QComboBox#dockCombo:hover, %R QDoubleSpinBox#dockSpin:hover, %R QLineEdit#dockField:hover { border-color: @lineStrong; }
%R QComboBox#dockCombo:focus, %R QDoubleSpinBox#dockSpin:focus, %R QLineEdit#dockField:focus { border: 2px solid @focus; }
%R QComboBox#dockCombo QAbstractItemView { background: @raised; color: @t; border: 1px solid @lineDefault; selection-background-color: @overlay; outline: 0; }
%R QLabel#tagPill { background: @raised; color: @t2; border: 1px solid @lineDefault; border-radius: 11px; min-height: 20px; max-height: 20px; padding: 0 8px; font-size: 12px; font-weight: 600; }
%R QPushButton#platformToggle { background: @base; color: @t3; border: 1px solid @line; border-radius: 10px; min-height: 36px; font-size: 13px; font-weight: 600; padding: 0 8px; }
%R QPushButton#platformToggle:checked { color: @t; border-color: @emberLine; }
%R QPushButton#platformToggle[keyFocus="true"] { border: 2px solid @focus; }
%R QPushButton#platformToggle:disabled { background: transparent; color: @t3; border: 1px dashed @line; }
%R QPushButton#tagChip { background: @raised; color: @t2; border: 1px solid @lineDefault; border-radius: 11px; min-height: 20px; max-height: 20px; padding: 0 8px; font-size: 12px; font-weight: 600; }
%R QPushButton#tagChip:hover { color: @t; border-color: @lineStrong; }
%R QPushButton#tagAdd { background: transparent; color: @t3; border: 1px dashed @lineDefault; border-radius: 11px; min-height: 20px; max-height: 20px; padding: 0 8px; font-size: 12px; font-weight: 600; }
%R QPushButton#tagAdd:hover { color: @t; }
%R QPushButton#tagChip[keyFocus="true"], %R QPushButton#tagAdd[keyFocus="true"] { border: 2px solid @focus; }
%R QPushButton#categoryResult { background: transparent; border: 1px solid transparent; border-radius: 10px; text-align: left; padding: 0; min-height: 60px; max-height: 60px; }
%R QPushButton#categoryResult:hover { background: @hover; }
%R QPushButton#categoryResult:checked { background: @emberTint; border-color: @emberLine; }
%R QLabel#keyCap { background: @raised; color: @t; border: 1px solid @lineDefault; border-radius: 5px; padding: 1px 7px; font-family: "JetBrains Mono", Consolas, "DejaVu Sans Mono", monospace; font-size: 12px; font-weight: 600; }
%R QLabel#adviceCard { background: @warnTint; color: @t; border: 1px solid @warn; border-radius: 10px; padding: 10px 12px; font-size: 12.5px; }
%R QLabel#recTime { font-family: @display; font-size: 18px; font-weight: 700; color: @t; }
%R QWidget#slimStrip { background: @bg; }
%R QLabel#slimTime { font-size: 10.5px; font-weight: 700; color: @slimTime; }
%R QPushButton#slimScene { background: @base; color: @t2; border: 1px solid @line; border-radius: 10px; font-size: 14px; font-weight: 700; }
%R QPushButton#slimScene:hover { color: @t; background: @raised; }
%R QPushButton#slimScene[current="true"] { background: @ember; color: #ffffff; border-color: @ember; }
%R QPushButton#slimScene[keyFocus="true"] { border: 2px solid @focus; }
%R QFrame#hline { background: @line; border: 0; }
%R QFrame#vline { background: @line; border: 0; }
%R QLabel#miniTime { font-size: 12px; font-weight: 700; color: @t2; }
%R QLabel#miniTime[live="true"] { color: @liveText; }
%R QLabel#miniViewers { font-size: 12.5px; font-weight: 600; color: @t; }
%R QPushButton#miniScene { background: @base; color: @t2; border: 0; border-radius: 7px; min-height: 30px; max-height: 30px; padding: 0 10px; font-size: 12px; font-weight: 600; }
%R QPushButton#miniScene:hover { color: @t; background: @raised; }
%R QPushButton#miniScene[current="true"] { background: @ember; color: #ffffff; }
%R QPushButton#miniScene[keyFocus="true"] { border: 2px solid @focus; }
%R QWidget#wideChat { background: @base; border: 1px solid @line; border-radius: 12px; }
%R QDialog { background: @raised; color: @t; }
%R QDialog QLabel { color: @t; font-size: 13px; }
%R QDialog QLineEdit { background: @inset; color: @t; border: 1px solid @lineDefault; border-radius: 9px; min-height: 34px; padding: 0 10px; selection-background-color: @ember; selection-color: @onEmber; }
%R QDialog QLineEdit:focus { border: 2px solid @focus; }
%R QDialog QPushButton { background: @base; color: @t; border: 1px solid @lineDefault; border-radius: 9px; min-height: 32px; padding: 0 14px; font-size: 13px; font-weight: 600; }
%R QDialog QPushButton:hover { background: @overlay; }
%R QDialog QPushButton:default { background: @ember; color: @onEmber; border-color: @ember; }
%R QDialog QPushButton:focus { border: 2px solid @focus; }
)");
	return fill(s, c, QStringLiteral("#blufoxLiveDock"));
}

QString dialogStyleSheet(const ThemeColors &c, const QString &rootName)
{
	QString s = sharedRules() + QStringLiteral(R"(
%R { background: @bg; }
%R QFrame#footer { background: @footer; border: 0; border-top: 1px solid @line; }
%R QLabel#h1 { font-size: 22px; font-weight: 700; color: @t; }
%R QLabel#h2 { font-size: 17px; font-weight: 700; color: @t; }
%R QLabel#p { font-size: 15px; color: @t2; }
%R QLabel#pStrong { font-size: 15px; color: @t; }
%R QLabel#note { font-size: 14px; color: @t3; }
%R QLabel#subName { font-size: 13px; color: @t3; }
%R QFrame#stepBar { background: @line; border-radius: 2px; min-height: 4px; max-height: 4px; }
%R QFrame#stepBar[state="done"], %R QFrame#stepBar[state="now"] { background: @ember; }
%R QLabel#stepLabel { font-size: 13px; font-weight: 600; color: @t3; }
%R QLabel#stepLabel[state="done"] { color: @t2; }
%R QLabel#stepLabel[state="now"] { color: @t; font-weight: 700; }

%R QLabel#fieldLabel { font-size: 14px; font-weight: 600; color: @t; }
%R QLabel#fieldError { font-size: 13px; font-weight: 500; color: @bad; }
%R QLabel#fieldHint { font-size: 13px; color: @t3; }
%R QFrame#field { background: @field; border: 1.5px solid @buttonBorder; border-radius: 8px; min-height: 44px; }
%R QFrame#field[invalid="true"] { border-color: @bad; }
%R QFrame#field[focused="true"] { border-color: @focus; }
%R QFrame#field QLineEdit { background: transparent; border: 0; color: @t; font-size: 15px; padding: 0; selection-background-color: @ember; selection-color: @onEmber; }
%R QFrame#field QLineEdit[mono="true"] { font-family: Consolas, "JetBrains Mono", "DejaVu Sans Mono", monospace; font-size: 14px; }
%R QFrame#field QLabel#keyDots { color: @t; font-size: 15px; }
%R QComboBox#combo { background: @button; color: @t; border: 1px solid @buttonBorder; border-radius: 8px; min-height: 42px; padding: 0 12px; font-size: 15px; }
%R QComboBox#combo:focus { border: 2px solid @focus; }
%R QComboBox#combo QAbstractItemView { background: @menu; color: @t; border: 1px solid @buttonBorder; selection-background-color: @raised; }
%R QSpinBox#combo { background: @button; color: @t; border: 1px solid @buttonBorder; border-radius: 8px; min-height: 42px; padding: 0 12px; font-size: 15px; }

%R QPushButton#platformTile { background: @base; border: 1px solid @buttonBorder; border-radius: 12px; min-height: 76px; text-align: left; padding: 0; }
%R QPushButton#platformTile:checked { border: 2px solid @ember; }
%R QPushButton#platformTile:focus { border: 2px solid @focus; }
%R QPushButton#platformTile:checked:focus { border: 2px solid @focus; }
%R QLabel#tileName { font-size: 17px; font-weight: 700; color: @t; }
%R QLabel#tileSub { font-size: 13px; color: @t3; }
%R QFrame#chip { background: @base; border-radius: 8px; min-height: 36px; }
%R QLabel#chipName { font-size: 14px; font-weight: 600; color: @t; }
%R QLabel#chipQuality { font-size: 14px; color: @t3; }
%R QLabel#code { background: @base; border-radius: 12px; color: @t; min-height: 84px; }
%R QFrame#groupHead { border: 0; }
%R QLabel#groupTitle { font-size: 17px; font-weight: 700; color: @t; }
%R QLabel#keysNote { font-size: 13px; color: @t3; }
%R QCheckBox#plainCheck { color: @t; font-size: 14px; spacing: 8px; }

%R QPushButton#sceneTile { background: @base; border: 1px solid @buttonBorder; border-radius: 12px; padding: 0; text-align: left; }
%R QPushButton#sceneTile:checked { border: 2px solid @ember; }
%R QPushButton#sceneTile[keyFocus="true"] { border: 2px solid @focus; }
%R QLabel#tileLabel { font-size: 14px; font-weight: 600; color: @t; }
%R QPushButton#sceneTab { background: transparent; border: 1px solid transparent; border-radius: 8px; min-height: 36px; color: @t2; font-size: 14px; font-weight: 600; padding: 0 8px; }
%R QPushButton#sceneTab:checked { background: @raised; border-color: @buttonBorder; color: @t; }
%R QPushButton#sceneTab:hover { color: @t; }
%R QPushButton#sceneTab[keyFocus="true"] { border: 2px solid @focus; }
%R QLabel#devLabel { font-size: 15px; font-weight: 600; color: @t; }
%R QLabel#buildLine { font-size: 15px; font-weight: 500; color: @t; }
%R QLabel#buildLine[state="todo"] { color: @t3; }
%R QLabel#buildLine[state="now"] { font-weight: 700; }
)");
	return fill(s, c, QStringLiteral("#") + rootName);
}

QString menuStyleSheet(const ThemeColors &c)
{
	if (c.brand) {
		return fill(QStringLiteral(R"(
QMenu { background: @raised; border: 1px solid @lineDefault; border-radius: 10px; padding: 5px; color: @t; font-family: @font; font-size: 13px; }
QMenu::item { min-height: 32px; padding: 0 16px 0 10px; border-radius: 6px; background: transparent; }
QMenu::item:selected { background: @overlay; }
QMenu::item:disabled { color: @t3; }
QMenu::icon { padding-left: 10px; }
QMenu::separator { height: 1px; background: @line; margin: 4px 6px; }
)"),
			    c, QString());
	}
	return fill(QStringLiteral(R"(
QMenu { background: @menu; border: 1px solid @buttonBorder; border-radius: 8px; padding: 5px 0; color: @t; font-size: 14px; }
QMenu::item { min-height: 36px; padding: 0 16px 0 12px; background: transparent; }
QMenu::item:selected { background: @raised; }
QMenu::icon { padding-left: 12px; }
QMenu::separator { height: 1px; background: @line; margin: 4px 0; }
)"),
		    c, QString());
}

bool reducedMotion()
{
#ifdef _WIN32
	BOOL animations = TRUE;
	if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
		return !animations;
#endif
	return qEnvironmentVariableIsSet("BLUFOX_REDUCED_MOTION");
}

void repolish(QWidget *w)
{
	w->style()->unpolish(w);
	w->style()->polish(w);
	w->update();
}

void describe(QWidget *w, const QString &name, const QString &tooltip)
{
	w->setAccessibleName(name);
	w->setToolTip(tooltip.isEmpty() ? name : tooltip);
}

} // namespace blufox
