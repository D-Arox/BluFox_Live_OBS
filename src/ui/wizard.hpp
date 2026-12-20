// SPDX-License-Identifier: GPL-2.0-or-later
// Setup in three short steps: Connect (optional), Platforms, Ready. Each
// screen asks one thing in big type and has one ember button, bottom right.
#pragma once

#include "controls.hpp"
#include "theme.hpp"
#include "widgets.hpp"

#include "../core/speedtest.hpp"

#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <vector>

namespace blufox {

class SetupWizard : public QDialog {
	Q_OBJECT

public:
	enum Step { Connect = 0, Platforms = 1, Ready = 2 };
	// One wizard at a time; 'step' is where it opens.
	static void showWizard(QWidget *parent, int step = Connect);
	// Only the Connect step (the dock's "Connect BluFox").
	static void showConnect(QWidget *parent);

protected:
	void keyPressEvent(QKeyEvent *e) override;
	void showEvent(QShowEvent *e) override;

private:
	SetupWizard(QWidget *parent, int step, bool connectOnly);

	enum Page {
		ConnectStart,
		ConnectCode,
		Connected,
		CodeFailed,
		Pick,
		Key,
		Checking,
		Result,
	};

	QWidget *page(QVBoxLayout **layout);
	void buildStepBar();
	void setStep(int step);
	void showPage(Page p);
	void setFooter(QPushButton *left, QPushButton *quietRight, QPushButton *primary);
	void applyTheme();
	void focusMain();

	void startConnect();
	void refreshConnected();
	void refreshTiles();
	void pickNext();
	void showKeyPage();
	void saveKeyPage();
	void startCheck();
	void showResult(bool measured, SpeedResult result, const QString &failKey, SpeedTestBlock block);
	void addScenesOffer();
	void finish();

	ThemeColors colors_;
	bool connectOnly_ = false;
	int step_ = Connect;
	Page page_ = ConnectStart;
	QFrame *stepBar_;
	QFrame *stepBars_[3];
	QLabel *stepLabels_[3];
	QStackedWidget *pages_;
	QWidget *pageWidgets_[8];
	QFrame *footer_;
	QHBoxLayout *footerRow_;

	// Connect
	QPushButton *connectBtn_;
	QPushButton *skipBtn_;
	QPushButton *backBtn_;
	QPushButton *nextBtn_;
	QPushButton *skipRightBtn_;
	QLabel *startFox_;
	QLabel *code_;
	QPushButton *openBrowser_;
	QPushButton *copyCode_;
	Spinner *waitSpinner_;
	QString openUri_;
	QString userCode_;
	BigMark *connectedMark_;
	QLabel *connectedAvatar_;
	QLabel *connectedName_;
	BigMark *failedMark_;
	QLabel *failedTitle_;
	QLabel *failedText_;
	QPushButton *newCode_;

	// Platforms
	struct Tile {
		Platform platform;
		QPushButton *button;
		QLabel *tick;
		QLabel *sub;
		QLabel *logo;
	};
	std::vector<Tile> tiles_;
	std::vector<Platform> queue_;
	size_t queueIndex_ = 0;
	PlatformForm *form_;
	QString formId_; // the destination the key page edits
	bool formIsNew_ = true;

	// Ready
	QProgressBar *checkBar_;
	QLabel *checkText_;
	QLabel *checkStep_; // the rate the test sends now
	QTimer checkTicker_;
	qint64 checkStartMs_ = 0;
	qint64 checkDurationMs_ = 0; // the longest the running test can take
	QVBoxLayout *resultLayout_;
	QString lowerId_;
	int lowerHeight_ = 0;
	int lowerKbps_ = 0;
	ChoiceCard *lowerChoice_ = nullptr;
};

} // namespace blufox
