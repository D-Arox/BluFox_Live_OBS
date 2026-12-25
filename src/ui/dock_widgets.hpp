// SPDX-License-Identifier: GPL-2.0-or-later
// The parts of dock 4.0: the tab bar, scene tiles with their On air and
// Preview rings, quick action tiles, the health strip, event rows, the
// stream info line, stat cards and filter pills. Painted to match the
// boards in the dock's own colours and fonts (brandColors(), brandFont() in
// theme.hpp), and usable with the keyboard and a screen reader like any
// button.
#pragma once

#include "controls.hpp"
#include "theme.hpp"

#include "../core/health.hpp"
#include "../core/platforms.hpp"

#include <QAbstractButton>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>
#include <vector>

namespace blufox {

// A 30 px square button with a line icon and a tooltip ("Pop out", "More").
QToolButton *makeIconButton(const QString &icon, const QString &name, QWidget *parent, int size = 30);
void setIconButtonIcon(QToolButton *b, const QString &icon, const QColor &color, int px = 15);
// A button's line icon with the boards' gap (7 px) before the label.
void setButtonIcon(QPushButton *b, const QString &icon, const QColor &color, int px = 15);
void setButtonIcon(QPushButton *b, const QIcon &icon, int px);
// A switch in the dock's look: 40 x 22, coral when on, a muted ring when off.
void styleSwitch(Switch *s, const ThemeColors &c);

// A small label with an optional link on the right ("Scenes" … "All 5").
class SectionHead : public QWidget {
	Q_OBJECT
public:
	explicit SectionHead(const QString &text, QWidget *parent = nullptr);
	void setText(const QString &text);
	// An empty link hides it.
	void setLink(const QString &text);
	QPushButton *link() const { return link_; }

signals:
	void linkClicked();

private:
	QLabel *label_;
	QPushButton *link_;
};

// Live · Scenes · Chat · Activity, each with an optional count.
class DockTabs : public QFrame {
	Q_OBJECT
public:
	explicit DockTabs(QWidget *parent = nullptr);
	void addTab(const QString &id, const QString &text);
	void setCurrent(const QString &id);
	QString current() const { return current_; }
	void setBadge(const QString &id, int count);
	void setTabVisible(const QString &id, bool visible);
	void applyTheme(const ThemeColors &c);

signals:
	void chosen(const QString &id);

private:
	struct Tab {
		QString id;
		QString text;
		QPushButton *button = nullptr;
		QLabel *label = nullptr;
		int badge = 0;
	};
	void updateText(Tab &t);
	QHBoxLayout *row_;
	std::vector<Tab> tabs_;
	QString current_;
};

// A scene as a picture: its thumbnail, a coral ring while on air ("On air"),
// a blue one while in Studio Mode's preview ("Preview"), its number key in
// the corner and its name under it.
class SceneTile : public QAbstractButton {
	Q_OBJECT
public:
	explicit SceneTile(QWidget *parent = nullptr);
	void setScene(const QString &name, int key);
	QString scene() const { return name_; }
	void setImage(const QImage &image);
	void setState(bool onAir, bool preview);
	void setShowName(bool show);
	void setColors(const ThemeColors &c);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override;

protected:
	void paintEvent(QPaintEvent *) override;
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void enterEvent(QEnterEvent *e) override;
	void leaveEvent(QEvent *e) override;

private:
	void describeSelf();
	KeyboardFocus keyFocus_;
	ThemeColors c_;
	QString name_;
	int key_ = 0;
	QImage image_;
	bool onAir_ = false;
	bool preview_ = false;
	bool showName_ = true;
	bool hover_ = false;
};

// A quick action: icon, name, an amber note ("3:00") and its hotkey. In the
// editor it is dashed with a move handle and can be selected.
class ActionTile : public QAbstractButton {
	Q_OBJECT
public:
	explicit ActionTile(QWidget *parent = nullptr);
	void set(const QString &icon, const QString &name, const QString &note, const QString &hotkey);
	void setEditing(bool editing);
	void setSelected(bool selected);
	void setActive(bool active); // e.g. alerts paused, recording: drawn in coral
	void setColors(const ThemeColors &c);
	QSize sizeHint() const override { return QSize(96, 74); }
	QSize minimumSizeHint() const override { return QSize(64, 74); }

protected:
	void paintEvent(QPaintEvent *) override;
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void enterEvent(QEnterEvent *e) override;
	void leaveEvent(QEvent *e) override;

private:
	KeyboardFocus keyFocus_;
	ThemeColors c_;
	QString icon_, name_, note_, hotkey_;
	bool editing_ = false;
	bool selected_ = false;
	bool active_ = false;
	bool hover_ = false;
};

// "● Twitch 6.0 Mb/s  ● YouTube 12 dropped  ● CPU 38 %": wraps onto more
// lines when narrow; a click opens Stream health.
class HealthStrip : public QAbstractButton {
	Q_OBJECT
public:
	struct Item {
		QString label;
		QString value;
		HealthTone tone = HealthTone::Ok;
	};
	explicit HealthStrip(QWidget *parent = nullptr);
	void setItems(const std::vector<Item> &items);
	void setColors(const ThemeColors &c);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override;

protected:
	void paintEvent(QPaintEvent *) override;
	void focusInEvent(QFocusEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	// Lays the items out in 'w' and returns the height (and the positions).
	int layoutItems(int w, std::vector<QRect> *rects) const;
	KeyboardFocus keyFocus_;
	ThemeColors c_;
	std::vector<Item> items_;
};

// One event: a tinted icon with the platform's mark, "mira_plays raided",
// "342 viewers", and when it happened; or its actions (Replay alert,
// Shout-out, Thank in chat) while hovered or focused.
class EventRow : public QFrame {
	Q_OBJECT
public:
	explicit EventRow(QWidget *parent = nullptr);
	void set(const QString &icon, const QColor &tint, Platform platform, bool hasPlatform, const QString &title,
		 const QString &detail, const QString &when);
	// Actions shown on hover / focus; an empty list shows only the time.
	struct Action {
		QString icon;
		QString name;
		std::function<void()> run;
	};
	void setActions(const std::vector<Action> &actions, const ThemeColors &c);
	void setColors(const ThemeColors &c);

protected:
	bool event(QEvent *e) override;
	bool eventFilter(QObject *o, QEvent *e) override;

private:
	void showActions(bool show);
	QLabel *icon_;
	QLabel *title_;
	QLabel *detail_;
	QLabel *when_;
	QWidget *actions_;
	QHBoxLayout *actionsRow_;
	ThemeColors c_;
};

// The stream info line: box art, the title, the category and the platforms'
// marks, and the pencil that opens Stream info.
class InfoLine : public QFrame {
	Q_OBJECT
public:
	explicit InfoLine(QWidget *parent = nullptr);
	void set(const QString &title, const QString &meta, const QImage &boxArt,
		 const std::vector<Platform> &platforms);
	void setColors(const ThemeColors &c);
	QToolButton *editButton() const { return edit_; }

signals:
	void editClicked();

private:
	QLabel *art_;
	QLabel *title_;
	QLabel *meta_;
	QHBoxLayout *marks_;
	QToolButton *edit_;
	ThemeColors c_;
	QImage boxArt_;
	std::vector<Platform> platforms_;
};

// A box art picture (3:4, rounded) or the category's first letter.
QPixmap boxArtPixmap(const QImage &art, const QString &fallback, int width, qreal dpr, const ThemeColors &c);

// A number with what it is: "1,612" / "Peak viewers · +21 %".
class StatCard : public QFrame {
	Q_OBJECT
public:
	explicit StatCard(QWidget *parent = nullptr);
	void set(const QString &value, const QString &label, const QString &change = QString());

private:
	QLabel *value_;
	QLabel *label_;
};

// All · Follows · Subs · Bits · Raids · Tips
class FilterPills : public QWidget {
	Q_OBJECT
public:
	explicit FilterPills(QWidget *parent = nullptr);
	void addPill(const QString &id, const QString &text);
	void setCurrent(const QString &id);
	QString current() const { return current_; }

signals:
	void chosen(const QString &id);

private:
	std::vector<std::pair<QString, QPushButton *>> pills_;
	QString current_;
};

// A two-way switch drawn as the boards' segmented control (Direct /
// Studio mode, Starting soon / Gameplay / Just chatting).
class Segmented : public QFrame {
	Q_OBJECT
public:
	explicit Segmented(QWidget *parent = nullptr);
	void setItems(const QStringList &ids, const QStringList &texts);
	void setCurrent(const QString &id);
	QString current() const { return current_; }
	void setTinted(bool tinted); // the current one in coral (Start on)

signals:
	void chosen(const QString &id);

private:
	QHBoxLayout *row_;
	std::vector<std::pair<QString, QPushButton *>> items_;
	QString current_;
	bool tinted_ = false;
};

} // namespace blufox
