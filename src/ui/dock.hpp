// SPDX-License-Identifier: GPL-2.0-or-later
// The "BluFox Live" dock, made for a glance: one big state on top (the
// status band), the platforms as switches with a coloured word, one button.
// Numbers live in Details, tools in the band's "…" menu. Anything that can't
// be used right now is hidden, not greyed out.
#pragma once

#include "chat_view.hpp"
#include "controls.hpp"
#include "theme.hpp"

#include "../core/quality.hpp"
#include "../core/status.hpp"

#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <map>

namespace blufox {

struct OutputStatus;

class BluFoxDock : public QWidget {
	Q_OBJECT

public:
	explicit BluFoxDock(QWidget *parent = nullptr);
	void applyTheme();
	// The separate chat dock is open: the Chat tab hides.
	void setChatDocked(bool docked);

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	struct Row {
		PlatformRow *row = nullptr;
		Switch *toggle = nullptr;
		StatusWord *status = nullptr;
		QPushButton *fix = nullptr;
		QPushButton *start = nullptr;
	};

	QWidget *buildStreamPage();
	void buildMenu();
	void refresh();
	void refreshBand(const QVector<OutputStatus> &statuses, bool live);
	void refreshRows(const QVector<OutputStatus> &statuses, bool live);
	void refreshNotice(const QVector<OutputStatus> &statuses, bool live);
	void refreshActions(const QVector<OutputStatus> &statuses, bool live);
	void refreshLayoutCard(bool live);
	void refreshDetails(const QVector<OutputStatus> &statuses);
	void refreshLayout();
	void queuePin();
	void updatePin();
	int bandBottom() const;
	void updateChatPolling();
	Row &rowFor(const QString &key);
	void goLive();
	void askEndStream();
	void closeSheet();
	void openSettings(const QString &editId = QString());
	void openWizard(int step);
	void signIn();
	void setTitle();
	void matchTwitch(QString id, VideoSettings twitch);
	void flash(const QString &text);
	void setDetailsOpen(bool open, bool animate);
	void setTab(bool chat);
	QString formatNumber(int n) const;

	ThemeColors colors_;
	bool live_ = false;
	bool wide_ = false;
	bool chatDocked_ = false;
	bool chatTab_ = false;
	bool dockVisible_ = false;
	bool tokenRejected_ = false;
	QString twitchNoteKey_;
	QualityNoteDismissal aboveDismissed_;
	bool updateNoteHidden_ = false;

	// tabs
	QFrame *tabs_;
	QPushButton *streamTabButton_;
	QPushButton *chatTabButton_;
	QLabel *badge_;
	QWidget *body_;
	QFrame *streamColumn_;
	QWidget *streamPage_ = nullptr;
	ChatPanel *chat_;

	// band
	QFrame *band_;
	QWidget *bandTopHost_;
	QLabel *bandAvatar_;
	Dot *liveDot_;
	QLabel *bandTop_;
	QLabel *bandRight_;
	QToolButton *more_;
	QMenu *menu_;
	QLabel *bigState_;
	QLabel *bandSub_;
	QTimer clock_;

	// The whole column scrolls as one; the action buttons stay in the flow
	// right under the list and are pinned below it only when it doesn't fit.
	QScrollArea *scroll_;
	QWidget *flow_;
	QVBoxLayout *flowLayout_;
	QFrame *pinBar_;
	QVBoxLayout *pinLayout_;
	bool pinned_ = false;
	bool pinQueued_ = false;
	QVBoxLayout *noticeLayout_;
	Notice *notice_;
	QString noticeKey_;
	QProgressBar *noticeBar_ = nullptr;
	QFrame *layoutCard_;
	QLabel *layoutFox_;
	QLabel *layoutThumb_;
	QLabel *layoutText_;
	QPushButton *layoutApply_;
	QFrame *list_;
	QVBoxLayout *rowsLayout_;
	std::map<QString, Row> rows_;
	QFrame *emptyCard_;
	QLabel *emptyTitle_;
	QLabel *emptyText_;

	// actions
	QWidget *actionBar_;
	QPushButton *goLive_;
	QPushButton *addPlatform_;
	QPushButton *connectLine_;
	QLabel *connectFox_;
	QLabel *connectChevron_;
	QWidget *liveActions_;
	QWidget *liveExtras_;
	QPushButton *clip_;
	QPushButton *marker_;
	QPushButton *end_;
	Disclosure *detailsToggle_;
	QFrame *details_;
	QLabel *uploadValue_;
	QProgressBar *uploadMeter_;
	QLabel *droppedValue_;
	QLabel *dropAdvice_;
	QWidget *chatRow_;
	QLabel *chatValue_;
	QWidget *adRow_;
	QLabel *adValue_;
	QWidget *momentsRow_;
	QLabel *momentsValue_;
	QWidget *raidRow_;
	QLabel *raidValue_;
	QLabel *feedback_;
	QTimer clipTimer_;

	// End stream sheet
	QWidget *scrim_;
	QFrame *sheet_;
	QLabel *sheetTitle_;
	QLabel *sheetText_;
	QPushButton *sheetEnd_;
	QPushButton *sheetKeep_;
	QPointer<QWidget> focusBeforeSheet_;
};

// Docks › BluFox Live Chat: the same chat list in a dock of its own, for
// people who want chat somewhere else. The main dock's Chat tab hides while
// this one is open.
class ChatDockWidget : public QWidget {
	Q_OBJECT
public:
	explicit ChatDockWidget(QWidget *parent = nullptr);
	void applyTheme();
	ChatPanel *panel() const { return panel_; }

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	ChatPanel *panel_;
	ThemeColors colors_;
};

} // namespace blufox
