// SPDX-License-Identifier: GPL-2.0-or-later
// First-run wizard: (1) connect BluFox or skip, (2) add platforms,
// (3) quality check with the upload estimate.
#pragma once

#include "theme.hpp"
#include "widgets.hpp"

#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace blufox {

class SetupWizard : public QDialog {
	Q_OBJECT

public:
	explicit SetupWizard(QWidget *parent = nullptr);
	static void showWizard(QWidget *parent);

private:
	QWidget *buildConnectStep();
	QWidget *buildPlatformsStep();
	QWidget *buildQualityStep();
	void goTo(int step);
	void refreshConnect();
	void refreshPlatformList();
	void refreshQuality();
	void refreshSpeedTest();
	void addFromForm();
	void removeDestination(const QString &id);

	ThemeColors colors_;
	int step_ = 0;
	QLabel *stepLabel_;
	QStackedWidget *pages_;
	QPushButton *back_;
	QPushButton *skip_;
	QPushButton *next_;

	// Step 1
	QLabel *connectState_;
	QPushButton *connect_;
	DeviceCodePanel *devicePanel_;

	// Step 2
	QStackedWidget *platformStack_;
	PlatformPicker *picker_;
	DestinationForm *form_;
	QWidget *added_;
	QVBoxLayout *addedRows_;

	// Step 3
	QDoubleSpinBox *uploadMbps_;
	QPushButton *speedTest_;
	QPushButton *speedTestCancel_;
	QLabel *speedTestInfo_;
	QLabel *speedTestResult_;
	int plannedTotalKbps_ = 0;
	QVBoxLayout *qualityRows_;
	QWidget *qualityRowsHost_;
	QLabel *total_;
	QLabel *verdict_;
	StatusDot *verdictDot_;
	QPushButton *verdictAction_;
	QVBoxLayout *suggestions_;
	QWidget *suggestionsHost_;
};

} // namespace blufox
