// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's read-only chat: Twitch and YouTube lines from BluFox in one list,
// a platform icon on each line, lines a moderator deleted taken away.
//
// DOCK ONLY. This widget lives in the BluFox Live dock, the streamer's own
// panel. It is never an OBS source, never added to a scene and never part of
// any output, and the plugin offers no way to put it there: Twitch's Terms of
// Service forbid showing merged chat of other platforms on the Twitch stream.
#pragma once

#include "theme.hpp"

#include <QLabel>
#include <QTextBrowser>
#include <QWidget>

namespace blufox {

// A text browser that loads nothing but the platform icons (no files, no
// network): every chat text is escaped, and any other resource is refused.
class ChatBrowser : public QTextBrowser {
	Q_OBJECT
public:
	explicit ChatBrowser(QWidget *parent = nullptr);
	QVariant loadResource(int type, const QUrl &name) override;
};

class ChatView : public QWidget {
	Q_OBJECT
public:
	explicit ChatView(QWidget *parent = nullptr);
	void applyTheme(const ThemeColors &c);
	// Rebuilds the list from BluFoxApi's chat.
	void refresh();

private:
	ThemeColors colors_;
	QLabel *status_;
	ChatBrowser *view_;
	QLabel *note_;
};

} // namespace blufox
