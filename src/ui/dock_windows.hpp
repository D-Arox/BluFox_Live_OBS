// SPDX-License-Identifier: GPL-2.0-or-later
// Windows of their own: the chat (a separate window you can put on a second
// screen and keep on top) and the mini bar (time, viewers, scenes and three
// actions in one strip that floats over the game).
//
// The chat window shows the same dock-only chat as the dock: it is the
// streamer's own window, never an OBS source, never in a scene or output.
// In it the streamer can also write in Twitch chat as themselves, have the
// BluFox bot delete a line, time out or ban its author, and switch
// followers-only and emote-only.
#pragma once

#include "chat_view.hpp"
#include "dock_widgets.hpp"
#include "theme.hpp"

#include <QHash>
#include <QLineEdit>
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
	void refreshTools();
	void send();
	void say(const QString &text, bool problem = false);
	void moderate(const QString &messageId, int action, const QString &name);
	ChatPanel *panel_;
	FilterPills *filters_;
	QToolButton *pin_;
	// Followers-only and emote-only (Twitch's chat modes).
	QFrame *modes_;
	Switch *followers_;
	Switch *emote_;
	// Send as yourself (Twitch).
	QFrame *composer_;
	QLineEdit *input_;
	QToolButton *send_;
	QLabel *status_;
	QTimer statusTimer_;
	// Lines handed to the BluFox bot to delete, and when.
	QHash<QString, qint64> deleting_;
	QTimer deleteCheck_;
	ThemeColors colors_;
	bool onTop_ = false;
	bool sending_ = false;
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
	QLabel *viewersIcon_;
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
