// SPDX-License-Identifier: GPL-2.0-or-later
// Tools › BluFox Live Platforms: one calm page with three groups (your
// platforms, your BluFox account, updates). Everything about a platform is
// one click away on its own page. Changes apply right away.
#pragma once

#include "controls.hpp"
#include "theme.hpp"
#include "widgets.hpp"

#include "../multistream/config.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <map>

namespace blufox {

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	// One window; 'editId' opens that platform's page.
	static void showSettings(QWidget *parent, const QString &editId = QString());

private:
	explicit SettingsDialog(QWidget *parent);
	QFrame *group(const QString &title, QVBoxLayout *into, QWidget **headRight, QVBoxLayout **body);
	void refreshPlatforms();
	void refreshAccount();
	void refreshUpdates();
	void openEdit(const QString &id);
	void openNew(Platform p);
	void showList();
	void saveEdit();
	void removeConfirmed(const QString &id);
	void testConnection(const QString &id);

	ThemeColors colors_;
	QStackedWidget *stack_;
	QWidget *listPage_;
	QWidget *pickPage_;
	QWidget *editPage_;
	QVBoxLayout *platformsBody_;
	QPushButton *addButton_;
	QVBoxLayout *accountBody_;
	QVBoxLayout *updatesBody_;
	QLabel *keysNote_;
	QLabel *lockIcon_;
	PlatformForm *form_;
	QPushButton *backToList_;
	QPushButton *removeOnEdit_;
	QPushButton *saveEdit_;
	QPushButton *cancelEdit_;
	QPushButton *close_;
	QFrame *footer_;
	QString editId_;
	bool editIsNew_ = false;
	QString confirmingRemove_;
	std::map<QString, QString> probeText_; // id -> result of Test connection
	std::map<QString, bool> probeOk_;
};

} // namespace blufox
