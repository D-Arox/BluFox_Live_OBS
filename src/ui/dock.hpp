// SPDX-License-Identifier: GPL-2.0-or-later
// The "BluFox Live" dock, made for a glance. A sidebar (Home, Scenes, Chat,
// Settings) shows its words before the stream and folds into a slim rail of
// icons when you go live. Home is "Ready when you are" before the stream (what
// is left to do, where it goes, Go live) and the red live view while live (time,
// platforms with their health, Clip and Marker, scenes, End stream). Numbers
// live in Details, tools in the header's "…" menu. Anything that can't be used
// right now is hidden, not greyed out.
#pragma once

#include "chat_view.hpp"
#include "controls.hpp"
#include "dock_parts.hpp"
#include "theme.hpp"

#include "../core/quality.hpp"
#include "../core/status.hpp"
#include "../scenes/obs_scenes.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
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
	// The separate chat dock is open: Chat leaves the sidebar.
	void setChatDocked(bool docked);
	// OBS's scene list or its current scene changed.
	void scenesChanged();

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	enum class Page { Home, Scenes, Chat };

	struct Row {
		PlatformRow *row = nullptr;
		Switch *toggle = nullptr;
		QPushButton *fix = nullptr;
	};

	QWidget *buildHeader();
	QWidget *buildHomePage();
	QWidget *buildScenesPage();
	void buildMenu();
	void refresh();
	void refreshHeader(bool live);
	void refreshBand(const QVector<OutputStatus> &statuses, bool live);
	void refreshChecks(bool live);
	void refreshRows(const QVector<OutputStatus> &statuses, bool live);
	void refreshNotice(const QVector<OutputStatus> &statuses, bool live);
	void refreshActions(const QVector<OutputStatus> &statuses, bool live);
	void refreshLiveScenes(bool live);
	void refreshEvent();
	void refreshScenesPage(bool live);
	void refreshDetails(const QVector<OutputStatus> &statuses);
	void readScenes();
	void fitLiveScenes();
	void refreshLayout();
	void showPage(Page page);
	bool narrowRail() const;
	void applyRail(bool animate);
	void placeRail();
	void foldClicked();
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
	QString formatNumber(int n) const;

	ThemeColors colors_;
	bool live_ = false;
	bool wide_ = false;
	// Starts narrow (slim rail), so the dock never asks for the open
	// sidebar's width before it knows its own.
	bool narrow_ = true;
	bool chatDocked_ = false;
	bool dockVisible_ = false;
	bool tokenRejected_ = false;
	Page page_ = Page::Home;
	// A narrow dock: the sidebar opened over the page for a moment.
	bool railPeek_ = false;
	QString twitchNoteKey_;
	QualityNoteDismissal aboveDismissed_;
	bool updateNoteHidden_ = false;
	// What applying the Studio layout would change, per scene (a dry run,
	// read again when OBS's scenes or the layout change).
	bool scenesDirty_ = true;
	bool scenesKnown_ = false;
	ApplyReport scenes_;
	QStringList liveSceneNames_;
	QString currentScene_;

	// header
	QFrame *header_;
	QLabel *headerFox_;
	QLabel *brand_;
	QLabel *livePill_;
	QLabel *headerAvatar_;
	QLabel *headerName_;
	QToolButton *more_;
	QMenu *menu_;

	// sidebar and pages
	QWidget *body_;
	QHBoxLayout *bodyRow_;
	NavRail *rail_;
	QWidget *railSpace_;
	QStackedWidget *pages_;
	QWidget *homePage_;
	QWidget *scenesPage_;
	ChatPanel *chat_;

	// Home: one scrolling column; the main button stays below it.
	QScrollArea *scroll_;
	QFrame *band_;
	QWidget *bandTopHost_;
	Dot *liveDot_;
	QLabel *bandTop_;
	QLabel *bandRight_;
	QLabel *bigState_;
	QLabel *bandSub_;
	QTimer clock_;
	QWidget *flow_;
	QLabel *homeTitle_;
	QVBoxLayout *noticeLayout_;
	Notice *notice_;
	QString noticeKey_;
	QProgressBar *noticeBar_ = nullptr;
	QWidget *checks_;
	CheckRow *scenesCheck_;
	CheckRow *connectCheck_;
	CheckRow *speedCheck_;
	QLabel *streamTo_;
	QFrame *list_;
	QVBoxLayout *rowsLayout_;
	std::map<QString, Row> rows_;
	QFrame *emptyCard_;
	QLabel *emptyTitle_;
	QLabel *emptyText_;
	QWidget *clipRow_;
	QPushButton *clip_;
	QPushButton *marker_;
	QTimer clipTimer_;
	QLabel *liveScenesLabel_;
	QWidget *liveScenes_;
	QGridLayout *liveScenesGrid_;
	std::vector<QPushButton *> sceneButtons_;
	QFrame *eventLine_;
	QLabel *eventIcon_;
	QLabel *eventText_;
	QLabel *eventTime_;
	QWidget *liveExtras_;
	QLabel *feedback_;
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
	QFrame *bar_;
	QPushButton *goLive_;
	QPushButton *addPlatform_;
	QLabel *railHint_;
	QPushButton *end_;

	// Scenes
	QLabel *scenesNote_;
	QFrame *scenesCard_;
	QLabel *scenesCardTitle_;
	QLabel *scenesCardText_;
	QPushButton *scenesBuild_;
	QVBoxLayout *sceneRowsLayout_;
	std::vector<SceneRow *> sceneRows_;
	QFrame *scenesBar_;
	QPushButton *scenesUpdate_;
	QPushButton *scenesNotNow_;
	QLabel *scenesWait_;
	QLabel *scenesKeep_;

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
