// SPDX-License-Identifier: GPL-2.0-or-later
// The small parts the boards are built from: buttons, the switch, platform
// rows, notices, disclosures, the step bar, fields and choice cards. Every
// part keeps a native role for screen readers and works with the keyboard.
#pragma once

#include "theme.hpp"

#include "../core/platforms.hpp"

#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <functional>

namespace blufox {

// A button styled by the dock/dialog style sheet. kind: primary, secondary,
// quiet, danger, end, link; 'h' is the board's height in px.
QPushButton *makeButton(const QString &text, const char *kind, int h, QWidget *parent, const QString &icon = QString());
void setButtonKind(QPushButton *b, const char *kind);
void setTone(QWidget *w, const char *tone);

QLabel *makeLabel(const QString &text, const char *objectName, QWidget *parent, bool wrap = false);

// Whether a custom-painted part shows its focus ring: only for keyboard focus
// (Tab, Shift+Tab, a shortcut, or a key pressed while it has focus), never
// after a mouse click. A window or popup coming back keeps what it was; focus
// moved from code (e.g. arrow keys between choice cards) follows whether the
// window's focus last moved by keyboard. Keyboard users always see where they are.
class KeyboardFocus {
public:
	void focusIn(const QWidget *w, const QFocusEvent *e);
	void keyPressed() { on_ = true; }
	void mousePressed() { on_ = false; }
	bool shows(const QWidget *w) const { return on_ && w->hasFocus(); }

private:
	bool on_ = false;
};

// The same rule for a button drawn by the style sheet: it carries
// keyFocus="true" only while it has keyboard focus, and the style sheet draws
// its ring from [keyFocus="true"] instead of :focus.
void keyboardFocusRing(QWidget *w);

// The board's switch: a 44 x 26 track with a 20 px knob. A QCheckBox
// underneath, so keyboards and screen readers get a normal check box.
class Switch : public QCheckBox {
	Q_OBJECT
public:
	explicit Switch(QWidget *parent = nullptr);
	QSize sizeHint() const override { return track_ + QSize(4, 4); }
	QSize minimumSizeHint() const override { return sizeHint(); }
	void setColors(const QColor &on, const QColor &off, const QColor &focus);
	// A ring and knob colour while off (none: a plain track, white knob),
	// and the track's size (44 x 26 unless set).
	void setOffLook(const QColor &ring, const QColor &knob);
	void setTrackSize(const QSize &size);

protected:
	void paintEvent(QPaintEvent *) override;
	bool hitButton(const QPoint &) const override { return true; }
	void nextCheckState() override;
	void checkStateSet() override;
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	KeyboardFocus keyFocus_;
	QColor on_{0xff, 0x6a, 0x3d};
	QColor off_{0x4a, 0x4f, 0x5e};
	QColor focus_{0xff, 0x9a, 0x6b};
	QColor ring_;
	QColor knobOff_{0xff, 0xff, 0xff};
	QSize track_{44, 26};
	qreal pos_ = 0.0; // 0 off, 1 on
	QVariantAnimation anim_;
};

// A small spinning arc. Still (one static arc) when reduced motion is on.
class Spinner : public QWidget {
	Q_OBJECT
public:
	explicit Spinner(int px, QWidget *parent = nullptr);
	void setColor(const QColor &c);
	QSize sizeHint() const override { return QSize(px_, px_); }

protected:
	void paintEvent(QPaintEvent *) override;
	void showEvent(QShowEvent *) override;
	void hideEvent(QHideEvent *) override;

private:
	int px_;
	int angle_ = 0;
	QColor color_;
	QTimer timer_;
};

class Dot : public QWidget {
	Q_OBJECT
public:
	explicit Dot(int px, QWidget *parent = nullptr);
	void setColor(const QColor &c);
	QSize sizeHint() const override { return QSize(px_, px_); }

protected:
	void paintEvent(QPaintEvent *) override;

private:
	int px_;
	QColor color_;
};

// A dot (or spinner) and a bold coloured word: "Live", "Starting".
class StatusWord : public QWidget {
	Q_OBJECT
public:
	explicit StatusWord(QWidget *parent = nullptr);
	void set(const QString &word, const char *tone, const QColor &color, bool spin);

private:
	Dot *dot_;
	Spinner *spinner_;
	QLabel *word_;
};

// A grouped list row: 32 px logo, name, an optional subline, then whatever
// is put on the right (switch, status, buttons).
class PlatformRow : public QFrame {
	Q_OBJECT
public:
	PlatformRow(int minHeight, QWidget *parent = nullptr);
	void setPlatform(Platform p, const QString &name);
	// Empty text hides the subline. tone: "", "warn" or "bad".
	void setSub(const QString &text, const char *tone = "", bool spin = false, const QColor &spinColor = QColor());
	// The subline wraps onto a second line instead of being cut off.
	void setSubWraps(bool wrap);
	void setLast(bool last);
	void setConfirming(bool on);
	QHBoxLayout *right() { return right_; }
	void clearRight();
	QLabel *nameLabel() const { return name_; }

private:
	QLabel *logo_;
	QLabel *name_;
	QWidget *subRow_;
	Spinner *subSpinner_;
	QLabel *sub_;
	QHBoxLayout *right_;
	Platform platform_ = Platform::Custom;
};

// QFrame#notice[kind]: icon, title, text, and up to two actions.
class Notice : public QFrame {
	Q_OBJECT
public:
	explicit Notice(QWidget *parent = nullptr);
	void set(const char *kind, const QString &title, const QString &text, const ThemeColors &c);
	QHBoxLayout *actions() { return actions_; }
	void clearActions();
	QWidget *extra() { return extra_; }

protected:
	bool event(QEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;

private:
	// The buttons side by side while they fit, one under the other when
	// the notice is too narrow (a dock at 320 px, longer languages).
	void fitActions();

	QLabel *icon_;
	QLabel *title_;
	QLabel *text_;
	QWidget *extra_;
	QWidget *actionsHost_;
	QHBoxLayout *actions_;
};

// "Details" / "Advanced": a checkable QToolButton with a chevron and a
// summary in quieter text. The caller shows and hides the body.
class Disclosure : public QToolButton {
	Q_OBJECT
public:
	Disclosure(const QString &text, QWidget *parent = nullptr);
	void setSummary(const QString &summary);
	// 'focus' is the keyboard focus ring; invalid: the palette's highlight.
	void setColors(const QColor &text, const QColor &summary, const QColor &focus = QColor());
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent *) override;
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	KeyboardFocus keyFocus_;
	QString summary_;
	QColor text_, summaryColor_, focus_;
};

// The 52 px round mark on result screens: ok (tick), warn, info.
class BigMark : public QWidget {
	Q_OBJECT
public:
	explicit BigMark(QWidget *parent = nullptr);
	void set(const char *kind, const ThemeColors &c);
	QSize sizeHint() const override { return QSize(52, 52); }

protected:
	void paintEvent(QPaintEvent *) override;

private:
	QColor color_;
	QPixmap icon_;
};

// A round picture: the channel's profile picture, or its first letter on
// the boards' gradient.
QPixmap avatarPixmap(const QImage &image, const QString &name, int px, qreal dpr);

// A labelled text field with an optional trailing button, an error line
// (role alert for screen readers) and a hint line.
class Field : public QWidget {
	Q_OBJECT
public:
	Field(const QString &label, QWidget *parent = nullptr);
	QLineEdit *edit() const { return edit_; }
	void setLabel(const QString &text);
	void setTrailing(QWidget *w);
	void setError(const QString &text, const ThemeColors &c);
	void setHint(const QString &text);
	void setMono(bool mono);
	// Shows dots instead of the edit (a stored key that is never shown).
	void setStoredMode(bool stored);
	bool storedMode() const { return stored_; }

protected:
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	QLabel *label_;
	QFrame *box_;
	QLineEdit *edit_;
	QLabel *dots_;
	QHBoxLayout *boxRow_;
	QWidget *errorRow_;
	QLabel *errorIcon_;
	QLabel *error_;
	QLabel *hint_;
	bool stored_ = false;
};

// A radio choice drawn as the boards' card: indicator, bold title, subline.
class ChoiceCard : public QRadioButton {
	Q_OBJECT
public:
	ChoiceCard(const QString &title, const QString &sub, QWidget *parent = nullptr);
	void setColors(const ThemeColors &c);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override;

protected:
	void paintEvent(QPaintEvent *) override;
	bool hitButton(const QPoint &) const override { return true; }
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	KeyboardFocus keyFocus_;
	QString title_, sub_;
	ThemeColors colors_;
};

// Removes and deletes everything in a layout.
void clearLayout(QLayout *layout);

} // namespace blufox
