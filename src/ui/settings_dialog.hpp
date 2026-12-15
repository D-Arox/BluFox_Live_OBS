// SPDX-License-Identifier: GPL-2.0-or-later
// Tools > BluFox Live: platforms
#pragma once

#include "theme.hpp"

#include "../multistream/config.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>

#include <map>
#include <string>

namespace blufox {

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	explicit SettingsDialog(QWidget *parent = nullptr);
	~SettingsDialog() override;

	// Shows the Twitch rule warning for a set of destinations. Returns true
	// when there is nothing to warn about or the user wants to go on anyway.
	static bool confirmTwitchRules(const QVector<Destination> &destinations, QWidget *parent);

private:
	void fillTable();
	void addDestination();
	void editSelected();
	void removeDestination(const QString &id);
	void updateAccount();
	void save();

	ThemeColors colors_;
	QVector<Destination> destinations_;
	std::map<QString, std::string> pendingKeys_;
	QStringList removed_;
	QTableWidget *table_;
	QLabel *load_;
	QPushButton *edit_;
	QLabel *accountStatus_;
	QPushButton *account_;
	QCheckBox *updateCheck_;
};

} // namespace blufox
