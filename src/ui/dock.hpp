// SPDX-License-Identifier: GPL-2.0-or-later
// The "BluFox Live" dock: one status per platform, live time, upload,
// channel numbers from BluFox (when signed in), Clip and Marker.
#pragma once

#include "chat_view.hpp"
#include "theme.hpp"
#include "widgets.hpp"

#include "../core/quality.hpp"
#include "../core/status.hpp"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <map>

namespace blufox {

class PlatformRow;

class BluFoxDock : public QWidget {
	Q_OBJECT

public:
	explicit BluFoxDock(QWidget *parent = nullptr);
	void applyTheme();

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void refresh();
	void refreshSummary();
	void refreshBanner(const QVector<struct OutputStatus> &statuses);
	void openSettings();
	void matchTwitch(QString id, VideoSettings twitch);
	void explainMainAboveTwitch(const VideoSettings &twitch);
	void editDestination(const QString &id);
	void signIn();
	void setTitle();
	void flash(const QString &text);
	void refreshAvatar();
	void updateChatPolling();

	ThemeColors colors_;
	QLabel *logo_;
	QLabel *headline_;
	QLabel *liveTime_;
	QVBoxLayout *rowsLayout_;
	std::map<QString, PlatformRow *> rows_;
	QLabel *upload_;
	Banner *banner_;
	QWidget *channel_;
	QLabel *avatar_;
	QLabel *channelName_;
	QWidget *stats_;
	QLabel *viewers_;
	QLabel *chat_;
	QLabel *nextAd_;
	QLabel *moments_;
	QLabel *statsCaption_[4];
	QLabel *raid_;
	QPushButton *clip_;
	QPushButton *marker_;
	QLabel *feedback_;
	QPushButton *openBluFox_;
	QPushButton *title_;
	QPushButton *platforms_;
	QPushButton *account_;
	QWidget *chatSection_;
	QPushButton *chatToggle_;
	ChatView *chatView_;
	bool dockVisible_ = false;
	bool tokenRejected_ = false;
	int accountStyled_ = -1;
	QString updateTag_;
	QString updateUrl_;
};

} // namespace blufox
