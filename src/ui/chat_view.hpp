// SPDX-License-Identifier: GPL-2.0-or-later
// The read-only chat: Twitch and YouTube lines from BluFox in one list, a
// platform logo on each line, lines a moderator deleted marked as such.
//
// DOCK ONLY. This lives in the BluFox Live dock (its Chat tab, its wide
// layout) and in the optional "BluFox Live Chat" dock, the streamer's own
// panels. It is never an OBS source, never added to a scene and never part
// of any output, and the plugin offers no way to put it there: Twitch's
// Terms of Service forbid showing merged chat of other platforms on the
// Twitch stream.
#pragma once

#include "controls.hpp"
#include "theme.hpp"

#include <QHash>
#include <QLabel>
#include <QTimer>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QWidget>

namespace blufox {

// A text browser that loads nothing but the platform logos (no files, no
// network): every chat text is escaped, and any other resource is refused.
// With moderation on, each Twitch line is a "msg:<id>" anchor: hovering it
// shows Delete / Time out / Ban, and the context menu (right click, or the
// menu key on a line reached with Tab) offers the same.
class ChatBrowser : public QTextBrowser {
	Q_OBJECT
public:
	explicit ChatBrowser(QWidget *parent = nullptr);
	QVariant loadResource(int type, const QUrl &name) override;

signals:
	// The pointer is over the line with this message id ("" when over none);
	// 'lineRect' is the line's place in the viewport.
	void lineHovered(const QString &messageId, const QRect &lineRect);
	void lineMenu(const QString &messageId, const QPoint &globalPos);

protected:
	void mouseMoveEvent(QMouseEvent *e) override;
	void leaveEvent(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	QString messageAt(const QPoint &viewportPos, QRect *lineRect) const;
};

class ChatPanel : public QWidget {
	Q_OBJECT
public:
	enum class Mode {
		Tab,    // the dock's Chat tab: a one-line promise on top
		Column, // the wide dock's second column: "Chat" header
		Dock,   // the separate "BluFox Live Chat" dock: note and "…" menu
	};
	explicit ChatPanel(Mode mode, QWidget *parent = nullptr);
	void setMode(Mode mode);
	void applyTheme(const ThemeColors &c);
	void refresh();
	// Lines that arrived while this panel was hidden.
	int unread() const { return unread_; }
	void markRead();
	// Only one platform's lines (the chat window's All / Twitch / YouTube).
	enum class Filter { All, Twitch, YouTube };
	void setFilter(Filter f);
	// The chat window: Delete / Time out / Ban on Twitch lines (the BluFox
	// bot carries them out through BluFox).
	void setModeration(bool on);

signals:
	void unreadChanged(int count);
	void moderateRequested(const QString &messageId, int action, const QString &name);
	void connectRequested();
	void showInMainDock();

protected:
	void showEvent(QShowEvent *) override;
	void resizeEvent(QResizeEvent *) override;

private:
	void placePill();
	void showModBar(const QString &messageId, const QRect &lineRect);
	void hideModBar();
	void showModMenu(const QString &messageId, const QPoint &globalPos);
	void countUnread();
	Mode mode_;
	ThemeColors colors_;
	QLabel *note_;
	QFrame *head_;
	QLabel *headTitle_;
	QLabel *headNote_;
	QToolButton *options_;
	QStackedWidget *stack_;
	QWidget *signedOut_;
	QLabel *signedOutFox_;
	QPushButton *connect_;
	QWidget *empty_;
	QLabel *emptyTitle_;
	QLabel *emptyText_;
	QWidget *listHost_;
	ChatBrowser *view_;
	QPushButton *pill_;
	Filter filter_ = Filter::All;
	int unread_ = 0;
	int newBelow_ = 0;
	std::string lastSeen_; // platform + id of the newest line seen
	std::string lastRendered_;
	QString lastHtml_;
	bool rendering_ = false;
	bool moderation_ = false;
	QFrame *modBar_ = nullptr;
	QString modId_;
	QTimer modHide_;
	QHash<QString, QString> namesById_; // Twitch message id -> chatter's name, for the menu and the ban question
};

} // namespace blufox
