// SPDX-License-Identifier: GPL-2.0-or-later
// Small building blocks shared by the dock, the wizard and Settings.
#pragma once

#include "theme.hpp"

#include "../multistream/config.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <functional>
#include <string>

namespace blufox {

// Opens an https link in the browser. Only links we build or that come from
// fixed tables reach this; it refuses anything that is not https.
bool openHttpsLink(const QString &url);

// Opens OBS's own Settings window (the same as File -> Settings). OBS has no
// API to open a given page, so texts next to this name the page. Returns
// false when the menu entry could not be found.
bool openObsSettings();

// Plain-language note for a destination that depends on OBS's own stream
// while that is not set up; empty for MainStreamNeed::None.
QString mainNeedText(MainStreamNeed need);

// For a destination set to always share OBS's main encoder while OBS's own
// stream is not set up: explains it and offers "Use own encoder" or OBS's
// Settings. Returns true when the destination now uses its own encoder (saved).
bool offerOwnEncoder(const QString &id, QWidget *parent);

// "Remove Kick and delete its stored stream key?" Returns true on Yes.
bool confirmRemove(const QString &name, QWidget *parent);

// The bitrate a new destination starts with on the main canvas (see
// defaultBitrateKbps in core/quality.hpp).
int defaultBitrateFor(Platform platform, int height);

// "Extra encoder work before going live: Kick about 75 % of your main
// encoder (GPU)." for the given destinations; empty when all share.
QString extraEncoderLoadText(const QVector<Destination> &destinations);

// A coloured dot. Never used alone: there is always a text label next to it.
class StatusDot : public QWidget {
	Q_OBJECT
public:
	explicit StatusDot(QWidget *parent = nullptr);
	void setColor(const QColor &c);
	QSize sizeHint() const override { return QSize(10, 10); }

protected:
	void paintEvent(QPaintEvent *) override;

private:
	QColor color_;
};

// One line: a message and one action button.
class Banner : public QFrame {
	Q_OBJECT
public:
	explicit Banner(QWidget *parent = nullptr);
	void show(const QString &text, const QString &actionText, std::function<void()> action);
	void applyTheme(const ThemeColors &c);

private:
	QLabel *text_;
	QPushButton *action_;
	std::function<void()> callback_;
};

// "Your code: KXQ7-M2TF · Expires in 9:41 · Open in browser"
class DeviceCodePanel : public QWidget {
	Q_OBJECT
public:
	explicit DeviceCodePanel(QWidget *parent = nullptr);
	void begin(); // asks the server for a code
	void applyTheme(const ThemeColors &c);

signals:
	void finished(bool ok);

private:
	void tick();
	QLabel *intro_;
	QLabel *code_;
	QLabel *expiry_;
	QLabel *where_;
	QLabel *error_;
	QPushButton *open_;
	QPushButton *copy_;
	QPushButton *cancel_;
	QTimer countdown_;
	qint64 expiresAtMs_ = 0;
	QString uri_;
	QString openUri_;
	QString userCode_;
};

class PlatformPicker : public QWidget {
	Q_OBJECT
public:
	explicit PlatformPicker(QWidget *parent = nullptr);

signals:
	void picked(Platform p);
};

class DestinationForm : public QWidget {
	Q_OBJECT
public:
	explicit DestinationForm(QWidget *parent = nullptr);
	void setDestination(const Destination &d, bool isNew);
	Destination destination() const;
	// The key typed in this form, or empty if it was left unchanged.
	std::string takeKey();
	void applyTheme(const ThemeColors &c);
	void focusFirstField();

signals:
	void accepted();
	void cancelled();

private:
	bool validate();
	void updateForPlatform();
	void fillEncoders();
	void fillResolutions();
	void fillCanvases();
	void updateBitrateHint();

	Destination original_;
	bool isNew_ = true;
	bool bitrateTouched_ = false;
	bool settingBitrate_ = false;
	bool twitchIsMain_ = false;
	QLabel *icon_;
	QLabel *title_;
	QLabel *notice_;
	QLabel *nameLabel_;
	QLineEdit *name_;
	QLineEdit *server_;
	QLineEdit *key_;
	QToolButton *showKey_;
	QPushButton *help_;
	QCheckBox *startWithObs_;
	QToolButton *advancedToggle_;
	QWidget *advanced_;
	QComboBox *mode_;
	QComboBox *encoder_;
	QComboBox *resolution_;
	QSpinBox *bitrate_;
	QSpinBox *audio_;
	QComboBox *audioTrack_;
	QSpinBox *delay_;
	QComboBox *canvas_;
	QLabel *keyNote_;
	QLabel *error_;
	QPushButton *save_;
	QPushButton *cancel_;
};

class DestinationDialog : public QDialog {
	Q_OBJECT
public:
	// For a new destination, pass nullptr: the dialog starts with the picker.
	DestinationDialog(const Destination *existing, QWidget *parent = nullptr);
	Destination destination() const { return form_->destination(); }
	std::string takeKey() { return form_->takeKey(); }

private:
	PlatformPicker *picker_;
	DestinationForm *form_;
};

} // namespace blufox
