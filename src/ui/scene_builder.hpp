// SPDX-License-Identifier: GPL-2.0-or-later
// "Build my scenes" (board OBS-Scenes): three steps (Scenes, Devices, Preview),
// then the build with one line per scene, then "5 scenes ready". Same dialog
// look as setup: big question, one ember button bottom right.
//
// Offered only while BluFox is connected and BluFox Live is available to the
// connection (see BluFoxApi::liveAvailable); everywhere else the entry points
// are hidden.
#pragma once

#include "controls.hpp"
#include "obs_preview.hpp"
#include "theme.hpp"

#include "../scenes/layout.hpp"
#include "../scenes/obs_scenes.hpp"

#include <QComboBox>
#include <QGridLayout>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <memory>
#include <vector>

namespace blufox {

class SceneBuilderDialog : public QDialog {
	Q_OBJECT

public:
	// One at a time. Does nothing unless the builder may be offered.
	static void showBuilder(QWidget *parent);
	// The entry points' rule: connected, and BluFox Live is available.
	static bool available();

protected:
	void keyPressEvent(QKeyEvent *e) override;
	void closeEvent(QCloseEvent *e) override;
	void reject() override;
	void showEvent(QShowEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	explicit SceneBuilderDialog(QWidget *parent);
	~SceneBuilderDialog() override;

	enum Page { Scenes, Devices, Preview, Exists, Building, Done, Failed };

	QWidget *page(QVBoxLayout **layout);
	void buildStepBar();
	void showPage(Page p);
	// Sizes the dialog to the page: its full height when the screen allows,
	// otherwise the page scrolls (a page with a live preview only when even
	// its smallest preview doesn't fit).
	void fitToPage();
	void reflowTiles(int width);
	void reflowToScroll();
	int pageHeight(int width) const;
	int chromeHeight() const;
	void applyTheme();
	void refreshTiles();
	void fillDevices();
	void refreshDevicePreviews();
	void refreshPreview();
	void refreshPreviewNotes();
	void loadLayout();
	BuildChoices choices() const;
	std::vector<SceneTemplate> pickedTemplates() const;
	void startBuild();
	void runBuild(const QString &collection, bool fresh);
	void buildStep();
	void cancelBuild();
	void finishBuild();
	void later();
	void fail(const QString &text);

	ThemeColors colors_;
	Page page_ = Scenes;
	QFrame *stepBar_;
	QFrame *stepBars_[3];
	QLabel *stepLabels_[3];
	QScrollArea *scroll_;
	QStackedWidget *pages_;
	bool fitted_ = false;
	QWidget *pageWidgets_[7];
	QFrame *footer_;
	QPushButton *leftBtn_;
	QPushButton *quietBtn_;
	QPushButton *primaryBtn_;

	// Scenes
	struct Tile {
		SceneTemplate tpl;
		QPushButton *button;
		QLabel *thumb;
		QLabel *tick;
		QLabel *name;
	};
	std::vector<Tile> tiles_;
	QWidget *tilesHost_;
	QGridLayout *tilesGrid_;
	int tileColumns_ = 0;

	// Devices
	QComboBox *camera_;
	QComboBox *mic_;
	QComboBox *game_;
	SourcePreview *cameraPreview_;
	MicMeter *micMeter_;
	QLabel *gamePicture_;
	QLabel *devicesNote_;
	DeviceLists devices_;

	// Preview
	SourcePreview *bigPreview_;
	QWidget *tabs_;
	std::vector<QPushButton *> tabButtons_;
	SceneTemplate previewTpl_ = SceneTemplate::Gameplay;
	QLabel *previewText_;
	QVBoxLayout *previewNotes_;
	Notice *busyNotice_;

	// Exists
	ChoiceCard *updateChoice_;
	ChoiceCard *secondChoice_;
	QLabel *existsText_;

	// Building / Done / Failed
	QProgressBar *buildBar_;
	QVBoxLayout *buildList_;
	struct Line {
		QLabel *mark;
		Spinner *spinner;
		QLabel *text;
	};
	std::vector<Line> lines_;
	BigMark *doneMark_;
	QLabel *doneTitle_;
	QLabel *doneText_;
	QHBoxLayout *doneThumbs_;
	BigMark *failMark_;
	QLabel *failText_;

	Layout layout_;
	bool layoutLoaded_ = false;
	PreviewKit kit_;
	std::unique_ptr<SceneWriter> writer_;
	int buildIndex_ = 0;
	QString previousCollection_;
	QString targetCollection_;
	bool freshCollection_ = true;
	bool building_ = false;
	// OBS closes every dialog of its main window when it switches scene
	// collections: while the builder switches or builds, it stays open.
	bool switching_ = false;
	bool switchNow_ = false;
	QTimer stepTimer_;
};

} // namespace blufox
