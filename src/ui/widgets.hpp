// SPDX-License-Identifier: GPL-2.0-or-later
// Helpers shared by the dock, setup and Settings, and the platform form:
// the one form for a platform's key, server and quality, used by setup (one
// page per platform) and by Settings (a platform's own page).
#pragma once

#include "controls.hpp"
#include "theme.hpp"

#include "../multistream/config.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

#include <string>

namespace blufox {

// Opens an https link in the browser. Only links we build or that come from
// fixed tables reach this; it refuses anything that is not https.
bool openHttpsLink(const QString &url);

// Opens OBS's own Settings window (the same as File -> Settings). OBS has no
// API to open a given page, so texts next to this name the page. The plugin
// never changes OBS's settings itself. Returns false when the menu entry
// could not be found.
bool openObsSettings();

// Plain-language note for a destination that depends on OBS's own stream
// while that is not set up; empty for MainStreamNeed::None.
QString mainNeedText(MainStreamNeed need);

// The bitrate a new destination starts with on the main canvas (see
// defaultBitrateKbps in core/quality.hpp).
int defaultBitrateFor(Platform platform, int height);

// A new destination for 'p' with the defaults: the platform's own server,
// OBS's resolution and a bitrate the platform recommends for it.
Destination newDestination(Platform p);

QString platformName(Platform p);

class PlatformForm : public QWidget {
	Q_OBJECT
public:
	enum class Mode {
		Setup, // a page of the setup wizard
		Edit,  // a platform's page in Settings: stored key, more options
	};
	explicit PlatformForm(Mode mode, QWidget *parent = nullptr);
	// 'note' is the small line under the name ("Kick shows both on one page").
	void setDestination(const Destination &d, bool isNew, const QString &note = QString());
	Destination destination() const;
	// The key typed in this form, or empty if it was left unchanged.
	std::string takeKey();
	// Checks everything and shows problems inline. True when it can be saved.
	bool validate();
	// False while a field shows a problem the user has to fix first.
	bool canContinue() const { return canContinue_; }
	void applyTheme(const ThemeColors &c);
	void focusFirstField();

signals:
	void canContinueChanged(bool ok);
	void submitted(); // Enter in a field

private:
	void checkLive();
	void fillQualities();
	void fillEncoders();
	void fillCanvases();
	void setCanContinue(bool ok);

	Mode mode_;
	ThemeColors colors_;
	Destination original_;
	bool isNew_ = true;
	bool canContinue_ = true;
	QLabel *logo_;
	QLabel *title_;
	QLabel *note_;
	Field *name_;
	Field *server_;
	Field *key_;
	QPushButton *pasteServer_;
	QPushButton *pasteKey_;
	QPushButton *replaceKey_;
	QPushButton *help_;
	Disclosure *advancedToggle_;
	QFrame *advanced_;
	QVBoxLayout *advancedLayout_;
	QWidget *serverSlotTop_;
	QWidget *serverSlotAdvanced_;
	QComboBox *quality_;
	QLabel *qualityNote_;
	QWidget *more_;
	QComboBox *encoder_;
	QComboBox *audioTrack_;
	QSpinBox *delay_;
	QComboBox *canvas_;
	QLabel *canvasLabel_;
};

} // namespace blufox
