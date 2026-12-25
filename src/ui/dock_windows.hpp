// SPDX-License-Identifier: GPL-2.0-or-later
// Windows of their own: the chat (a separate window you can put on a second
// screen and keep on top) and the mini bar (time, viewers, scenes and three
// actions in one strip that floats over the game).
//
// The chat window shows the same read-only, dock-only chat as the dock: it is
// the streamer's own window, never an OBS source, never in a scene or output.
#pragma once

#include "chat_view.hpp"
#include "dock_widgets.hpp"
#include "theme.hpp"

#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <vector>

namespace blufox {

class ChatWindow : public QWidget {
	Q_OBJECT
public:
	static void showWindow(QWidget *near);
	static ChatWindow *current();
	void applyTheme();

protected:
	void changeEvent(QEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;

private:
	explicit ChatWindow(QWidget *parent);
	void setOnTop(bool on);
	ChatPanel *panel_;
	FilterPills *filters_;
	QToolButton *pin_;
	ThemeColors colors_;
	bool onTop_ = false;
};

class MiniBar : public QWidget {
	Q_OBJECT
public:
	static void toggle(QWidget *near);
	static bool isOpen();
	void refresh();
	void applyTheme();

protected:
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void changeEvent(QEvent *e) override;
	void paintEvent(QPaintEvent *e) override;

private:
	explicit MiniBar(QWidget *parent);
	void rebuildScenes();
	void setOnTop(bool on);
	ThemeColors colors_;
	QLabel *fox_;
	Dot *dot_;
	QLabel *time_;
	QLabel *viewers_;
	QHBoxLayout *scenesRow_;
	std::vector<QPushButton *> sceneButtons_;
	QStringList sceneNames_;
	std::vector<QToolButton *> actionButtons_;
	QToolButton *pin_;
	QToolButton *close_;
	QTimer clock_;
	QPoint dragFrom_;
	bool dragging_ = false;
};

} // namespace blufox
