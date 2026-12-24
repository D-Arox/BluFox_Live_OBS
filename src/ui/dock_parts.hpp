// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's own parts: the "Before you start" checklist rows and the scene
// rows of the Studio's layout. Built from the same style sheet as the rest.
#pragma once

#include "controls.hpp"
#include "theme.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <functional>
#include <vector>

namespace blufox {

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
