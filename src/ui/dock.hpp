// SPDX-License-Identifier: GPL-2.0-or-later
// The "BluFox Live" dock, 4.0: a cockpit for the stream.
//
// A header you can read from across the room (LIVE, time live, viewers), four
// tabs (Live, Scenes, Chat, Activity) and no nested pages. The Live tab follows
// the stream: before it a checklist (what is left, where it goes, the scene to
// start on, Go live), while live a control panel that fits without scrolling
// (stream info, scenes as pictures, quick actions, health, the latest event,
// Open chat and End stream), and afterwards the numbers and the moments to
// keep. Scenes has Studio Mode, transitions and the overlays of the scene on
// air; Activity has the alert queue. The dock rearranges itself for its width:
// a slim strip of icons, the standard column, or two columns when wide.
//
// Tools live in the header's "…" menu. Anything that can't be used right now
// is hidden, not greyed out.
#pragma once

#include "chat_view.hpp"
#include "controls.hpp"
#include "dock_parts.hpp"
#include "dock_widgets.hpp"
#include "theme.hpp"

#include "../core/activity.hpp"
#include "../core/health.hpp"
#include "../core/quality.hpp"
#include "../core/quick_actions.hpp"
#include "../core/status.hpp"
#include "../scenes/obs_scenes.hpp"

#include <obs-frontend-api.h>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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
#include <vector>

namespace blufox {

struct OutputStatus;
struct CategoryResult;
class MicMeter;

class BluFoxDock : public QWidget {
	Q_OBJECT

public:
	explicit BluFoxDock(QWidget *parent = nullptr);
	void applyTheme();
	// The separate chat dock is open: Chat leaves the tabs.
	void setChatDocked(bool docked);
	// OBS's scene list or its current scene changed.
	void scenesChanged();
	// Studio Mode, transitions, recording and the replay buffer changed in OBS.
	void obsEvent(enum obs_frontend_event event);

protected:
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	enum class Tab { Live, Scenes, Chat, Activity };
	enum class Size { Slim, Standard, Wide };
	enum class Phase { Before, During, After };
	enum class Sheet { None, Actions, StreamInfo, Health, Recording, Hotkeys };

	struct Row {
		PlatformRow *row = nullptr;
		Switch *toggle = nullptr;
		QPushButton *fix = nullptr;
	};

	// --- shell (dock.cpp)
	QWidget *buildHeader();
	QWidget *buildSlim();
	void buildMenu();
	void refresh();
	void refreshHeader();
	void refreshSlim();
	void refreshLayout();
	void showTab(Tab tab);
	void showSheet(Sheet sheet);
	void updateChatPolling();
	void updateQueuePolling();
	void popOut();
	void goLive();
	void askEndStream();
	void closeSheet();
	void openSettings(const QString &editId = QString());
	void openWizard(int step);
	void signIn();
	void flash(const QString &text);
	QString formatNumber(int n) const;
	std::vector<Platform> streamPlatforms() const;
	QString viewersText() const;

	// --- Live tab (dock_live.cpp)
	QWidget *buildLivePage();
	void buildBefore(QWidget *host, QVBoxLayout *col);
	void buildDuring(QWidget *host, QVBoxLayout *col);
	void buildAfter(QWidget *host, QVBoxLayout *col);
	void refreshLive(const QVector<OutputStatus> &statuses);
	void refreshInfoLine();
	void refreshChecks();
	void refreshRows(const QVector<OutputStatus> &statuses);
	void refreshNotice(const QVector<OutputStatus> &statuses);
	void refreshBar(const QVector<OutputStatus> &statuses);
	void refreshStartOn();
	void refreshLiveScenes();
	void refreshActions();
	void showActionChoices(QuickAction a);
	void askRaidTarget();
	void refreshHealth(const QVector<OutputStatus> &statuses);
	void refreshEvent();
	void refreshAfter();
	void refreshWide();
	void placeWideParts();
	void placeRows();
	Row &rowFor(const QString &key);
	void matchTwitch(QString id, VideoSettings twitch);

	// --- Scenes tab (dock_scenes.cpp)
	QWidget *buildScenesPage();
	void readScenes();
	void refreshScenesTab();
	void refreshStudioSync();
	void refreshTransitions();
	void refreshOverlays();
	void takeSnapshots();
	void snapshotReady(const QString &scene, const QImage &image);
	void sceneClicked(const QString &name, bool fromScenesTab);

	// --- Activity tab and the moment card (dock_activity.cpp)
	QWidget *buildActivityPage();
	QFrame *buildMomentCard(QWidget *parent);
	void refreshActivity();
	void refreshMoment();
	QString eventTitle(const QueueEntry &e) const;
	QString eventDetail(const QueueEntry &e) const;
	QString eventIcon(const QueueEntry &e, QColor *tint) const;
	QString agoText(qint64 ms) const;

	// --- sheets (dock_sheets.cpp)
	QWidget *buildActionsSheet();
	QWidget *buildStreamInfoSheet();
	QWidget *buildHealthSheet();
	QWidget *buildRecordingSheet();
	QWidget *buildHotkeysSheet();
	QWidget *sheetFrame(const QString &title, const QString &sub, QVBoxLayout **body, QWidget **footer);
	void openActionsEditor();
	void refreshActionsEditor();
	void refreshActionSettings();
	void openStreamInfo();
	void showCategoryResults(const QVector<CategoryResult> &results);
	void refreshInfoTags();
	void refreshInfoButton();
	void refreshHealthSheet(const QVector<OutputStatus> &statuses);
	void refreshRecordingSheet();
	void refreshHotkeysSheet();

	ThemeColors colors_;
	bool live_ = false;
	Phase phase_ = Phase::Before;
	Size size_ = Size::Standard;
	Tab tab_ = Tab::Live;
	Sheet openSheet_ = Sheet::None;
	bool chatDocked_ = false;
	bool dockVisible_ = false;
	bool tokenRejected_ = false;
	QString twitchNoteKey_;
	QualityNoteDismissal aboveDismissed_;
	bool updateNoteHidden_ = false;
	// What applying the Studio layout would change, per scene (a dry run).
	bool scenesDirty_ = true;
	bool scenesKnown_ = false;
	ApplyReport scenes_;
	QStringList sceneNames_;
	QString programScene_;
	QString previewScene_;
	StreamRecap recap_;
	bool highlightsPosting_ = false;
	bool highlightsPosted_ = false;
	int startViewers_ = -1;
	int previousPeak_ = -1; // the stream before this one, for the recap's change
	int activitySeen_ = 0;  // events seen when Activity was last open
	QString activitySeenKey_;
	QString momentQid_;
	QString momentDismissed_;
	QString momentModesAsked_;
	std::map<QString, BitrateMeter> meters_;
	std::map<QString, int> sentKbps_;
	double cpu_ = -1.0;
	std::map<QString, QImage> snapshots_; // the latest picture of each scene

	// header and tabs
	QStackedWidget *root_;
	QWidget *standard_;
	QFrame *header_;
	QLabel *headerFox_;
	QLabel *statusPill_;
	QWidget *viewersHost_;
	QLabel *viewersIcon_;
	QLabel *viewers_;
	std::vector<std::pair<qint64, int>> viewerHistory_; // (ms, viewers) of the last ten minutes
	QToolButton *popOut_;
	QToolButton *more_;
	QMenu *menu_;
	DockTabs *tabs_;
	QStackedWidget *pages_;
	QWidget *livePage_;
	QWidget *scenesPage_;
	ChatPanel *chat_;
	QWidget *activityPage_;
	QTimer clock_;
	QTimer snapshotTimer_;
	QTimer statsTimer_;

	// slim strip
	QWidget *slim_;
	QLabel *slimFox_;
	Dot *slimDot_;
	QLabel *slimTime_;
	QVBoxLayout *slimScenes_;
	std::vector<QPushButton *> slimSceneButtons_;
	QVBoxLayout *slimActions_;
	std::vector<ActionTile *> slimActionTiles_;
	QToolButton *slimExpand_;

	// Live tab: the home column (before / during / after) and its sheets
	QStackedWidget *liveStack_;
	QWidget *liveHome_;
	QScrollArea *scroll_;
	QWidget *leftCol_;
	QWidget *rightCol_;
	QVBoxLayout *rightLayout_;
	InfoLine *info_;
	QVBoxLayout *noticeLayout_;
	Notice *notice_;
	QString noticeKey_;
	QProgressBar *noticeBar_ = nullptr;
	QLabel *feedback_;
	QTimer feedbackTimer_;

	// before
	QWidget *beforeHead_;
	QWidget *before_;
	QLabel *beforeTitle_;
	QLabel *beforeSub_;
	SectionHead *checksHead_;
	QFrame *checksCard_;
	CheckRow *scenesCheck_;
	CheckRow *devicesCheck_;
	CheckRow *connectCheck_;
	CheckRow *speedCheck_;
	CheckRow *testCheck_;
	CheckRow *hotkeysCheck_;
	SectionHead *streamTo_;
	QFrame *list_;
	QVBoxLayout *rowsLayout_;
	std::map<QString, Row> rows_;
	QFrame *emptyCard_;
	QLabel *emptyTitle_;
	QLabel *emptyText_;
	SectionHead *startOnHead_;
	Segmented *startOn_;

	// during
	QWidget *during_;
	QVBoxLayout *duringLayout_;
	QFrame *moment_;
	QLabel *momentAvatar_;
	QLabel *momentKicker_;
	QLabel *momentTitle_;
	QLabel *momentArt_;
	QLabel *momentText_;
	QPushButton *momentScene_;
	QPushButton *momentShout_;
	QPushButton *momentThank_;
	QPushButton *momentFollowers_;
	QToolButton *momentClose_;
	SectionHead *liveScenesHead_;
	QWidget *liveScenes_;
	QGridLayout *liveScenesGrid_;
	std::vector<SceneTile *> liveTiles_;
	SectionHead *actionsHead_;
	QWidget *actionsGrid_;
	QGridLayout *actionsLayout_;
	std::vector<ActionTile *> actionTiles_;
	HealthStrip *health_;
	QWidget *eventBox_;
	QVBoxLayout *eventLayout_;
	std::vector<EventRow *> eventRows_;
	SectionHead *wideActivityHead_;
	SectionHead *wideChatHead_;
	ChatPanel *wideChat_;

	// after
	QWidget *after_;
	QLabel *afterTitle_;
	QLabel *afterSub_;
	StatCard *statPeak_;
	StatCard *statFollows_;
	StatCard *statSubs_;
	StatCard *statTips_;
	QLabel *afterNote_;
	SectionHead *momentsHead_;
	QVBoxLayout *momentsLayout_;
	QLabel *momentsEmpty_;

	// the pinned bar under the column
	QFrame *bar_;
	QPushButton *goLive_;
	QLabel *goLiveHint_;
	QPushButton *addPlatform_;
	QWidget *liveButtons_;
	QPushButton *openChat_;
	QPushButton *end_;
	QPushButton *postHighlights_;
	QPushButton *fullRecap_;
	QPushButton *newStream_;

	// End stream sheet
	QWidget *scrim_;
	QFrame *sheet_;
	QLabel *sheetTitle_;
	QLabel *sheetText_;
	QPushButton *sheetEnd_;
	QPushButton *sheetKeep_;
	QPointer<QWidget> focusBeforeSheet_;

	// Scenes tab
	Segmented *studioSwitch_;
	QWidget *studioBox_;
	SceneTile *previewTile_;
	SceneTile *programTile_;
	QLabel *previewLabel_;
	QLabel *programLabel_;
	QPushButton *switch_;
	QWidget *transBox_;
	QHBoxLayout *switchRow_;
	QWidget *directTrans_;
	QComboBox *transition_;
	QDoubleSpinBox *transitionLength_;
	SectionHead *allScenesHead_;
	QWidget *allScenes_;
	QGridLayout *allScenesGrid_;
	std::vector<SceneTile *> allTiles_;
	SectionHead *overlaysHead_;
	QFrame *overlaysCard_;
	QVBoxLayout *overlaysLayout_;
	QString overlaysKey_;
	SectionHead *syncHead_;
	QFrame *scenesCard_;
	QLabel *scenesCardTitle_;
	QLabel *scenesCardText_;
	QPushButton *scenesBuild_;
	QVBoxLayout *sceneRowsLayout_;
	std::vector<SceneRow *> sceneRows_;
	QWidget *syncButtons_;
	QPushButton *scenesUpdate_;
	QPushButton *scenesNotNow_;
	QLabel *scenesWait_;

	// Activity tab
	QFrame *queueCard_;
	QLabel *queueState_;
	QLabel *queueWaiting_;
	QLabel *queueLabel_;
	QProgressBar *queueProgress_;
	QPushButton *queueSkip_;
	QPushButton *queuePause_;
	QPushButton *queueTest_;
	FilterPills *filters_;
	QVBoxLayout *activityList_;
	std::vector<EventRow *> activityRows_;
	QFrame *activityEmpty_;
	QLabel *activityEmptyTitle_;
	QLabel *activityEmptyText_;
	QPushButton *activityAction_;
	QLabel *activityHint_;
	QTimer progressTimer_;

	// sheets
	QWidget *actionsSheet_;
	QuickActionLayout editLayout_;
	int editSelected_ = 0;
	QWidget *editGrid_;
	QGridLayout *editGridLayout_;
	std::vector<ActionTile *> editTiles_;
	ActionTile *editAdd_;
	Segmented *editColumns_;
	SectionHead *editSelectedHead_;
	QFrame *editSettings_;
	QVBoxLayout *editSettingsLayout_;
	QPoint dragStart_;
	int dragIndex_ = -1;

	QWidget *infoSheet_;
	QLabel *infoSub_ = nullptr;
	QLineEdit *infoTitle_;
	QLabel *infoTitleCount_;
	QLineEdit *infoSearch_;
	QAction *infoSearchIcon_ = nullptr;
	QLabel *infoSearchState_ = nullptr;
	int infoSearchSeq_ = 0;
	QLineEdit *infoTagEdit_ = nullptr;
	QStringList infoTagList_;
	bool infoTagsChanged_ = false;
	QFrame *infoCategory_;
	QLabel *infoCategoryArt_;
	QLabel *infoCategoryName_;
	QLabel *infoCategoryNote_;
	QFrame *infoResults_;
	QVBoxLayout *infoResultsLayout_;
	QWidget *infoTags_;
	QLabel *infoTagsNote_;
	std::vector<std::pair<QString, QPushButton *>> infoPlatforms_;
	QLabel *infoPlatformsNote_;
	QPushButton *infoUpdate_ = nullptr;
	QString infoCategoryId_;
	QString infoCategoryArtUrl_;
	QTimer infoSearchTimer_;

	QWidget *healthSheet_;
	QVBoxLayout *healthBars_;
	QLabel *dropAdvice_;
	SectionHead *healthPlatformsHead_;
	QVBoxLayout *healthPlatforms_;
	QVBoxLayout *beforeRowsHost_;
	QLabel *chatValue_;
	QLabel *adValue_;
	QLabel *raidValue_;
	QVBoxLayout *mixerLayout_;
	QFrame *mixerCard_;
	QStringList mixerNames_;
	std::vector<MicMeter *> meterWidgets_;
	std::vector<QToolButton *> muteButtons_;

	QWidget *recordSheet_;
	QLabel *recDot_;
	QLabel *recTime_;
	QLabel *recSub_;
	QPushButton *recToggle_;
	Switch *replaySwitch_;
	QLabel *replayText_;
	QPushButton *replaySave_;
	QVBoxLayout *savedLayout_;
	QLabel *savedEmpty_;
	Switch *replayClip_;
	QFrame *replayClipRow_;
	qint64 recordingSince_ = 0;
	struct SavedReplay {
		QString file;
		qint64 at = 0;
	};
	std::vector<SavedReplay> savedReplays_;

	QWidget *hotkeysSheet_;
	QVBoxLayout *hotkeysLayout_;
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
