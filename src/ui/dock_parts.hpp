// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's own parts: the sidebar (words before the stream, a slim rail of
// icons while live), the "Ready when you are" checklist rows and the scene
// rows of the Scenes page. Built from the same style sheet as the rest.
#pragma once

#include "controls.hpp"
#include "theme.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <functional>
#include <vector>

namespace blufox {

class NavRail : public QFrame {
	Q_OBJECT
public:
	static constexpr int kSlim = 52;
	static constexpr int kOpen = 140;

	explicit NavRail(QWidget *parent = nullptr);
	// A page is checkable and one of them is the current one; an action
	// (Settings) only clicks.
	QPushButton *addPage(const QString &id, const QString &icon, const QString &text);
	QPushButton *addAction(const QString &id, const QString &icon, const QString &text);
	void setCurrent(const QString &id);
	QString current() const { return current_; }
	void setItemVisible(const QString &id, bool visible);
	bool itemVisible(const QString &id) const;
	// Words or icons only. Animated (160 ms) unless reduced motion is on.
	void setOpen(bool open, bool animate);
	bool isOpen() const { return open_; }
	// The width right now (it moves while the rail opens or folds).
	int currentWidth() const { return width_; }
	// A count on a page's icon (0 hides it).
	void setBadge(const QString &id, int count);
	void applyTheme(const ThemeColors &c);

signals:
	void pageChosen(const QString &id);
	void actionChosen(const QString &id);
	void foldClicked();
	void widthChanged(int width);

private:
	struct Item {
		QString id;
		QString icon;
		QString text;
		QPushButton *button = nullptr;
		bool page = true;
	};
	QPushButton *add(const QString &id, const QString &icon, const QString &text, bool page);
	void setWidth(int w);
	void updateWords();
	void placeBadge();

	QVBoxLayout *items_;
	std::vector<Item> list_;
	QPushButton *fold_;
	QLabel *badge_;
	QString badgeFor_;
	QString current_;
	bool open_ = true;
	int width_ = kOpen;
	QVariantAnimation anim_;
	ThemeColors colors_;
};

// One line of "Ready when you are": a round mark, what it is, and at most one
// button. kind: "ok" (done), "todo" (something to do), "opt" (a choice).
class CheckRow : public QFrame {
	Q_OBJECT
public:
	explicit CheckRow(QWidget *parent = nullptr);
	void set(const char *kind, const QString &title, const QString &text, const ThemeColors &c);
	// An empty label hides the button.
	void setAction(const QString &label, const char *buttonKind, std::function<void()> run);
	QPushButton *button() const { return action_; }

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	// The button next to the words, or under them in a narrow dock.
	void placeAction(bool below);

	QGridLayout *grid_;
	bool below_ = false;
	QLabel *mark_;
	QLabel *title_;
	QLabel *text_;
	QPushButton *action_;
	std::function<void()> run_;
	QString markKey_;
};

// A scene of the Studio layout: its picture, name, overlays and whether OBS
// has it as the website does. The picture goes when the dock is narrow.
class SceneRow : public QFrame {
	Q_OBJECT
public:
	explicit SceneRow(QWidget *parent = nullptr);
	void set(const QString &name, const QString &sub, const QString &status, const char *tone,
		 const QPixmap &thumb);
	// The picture never makes the dock wider: it only shows where there is room.
	QSize minimumSizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	QLabel *thumb_;
	QLabel *name_;
	QLabel *sub_;
	QLabel *pill_;
	bool hasThumb_ = false;
};

} // namespace blufox
