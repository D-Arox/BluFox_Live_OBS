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

#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QWidget>

namespace blufox {

// A text browser that loads nothing but the platform logos (no files, no
// network): every chat text is escaped, and any other resource is refused.
class ChatBrowser : public QTextBrowser {
	Q_OBJECT
public:
	explicit ChatBrowser(QWidget *parent = nullptr);
	QVariant loadResource(int type, const QUrl &name) override;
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

signals:
	void unreadChanged(int count);
	void connectRequested();
	void showInMainDock();

protected:
	void showEvent(QShowEvent *) override;
	void resizeEvent(QResizeEvent *) override;

private:
	void placePill();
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
};

} // namespace blufox
