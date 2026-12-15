// SPDX-License-Identifier: GPL-2.0-or-later
// Reads the plugin's GitHub releases (at most once a day, only when enabled
// in Settings) and says when a newer one is out. Pre-releases count only
// with "Beta versions" on. The Windows self-update (src/net/updater.hpp)
// starts from what this finds; elsewhere the user gets a link.
#pragma once

#include <QObject>
#include <QString>

namespace blufox {

class UpdateCheck : public QObject {
	Q_OBJECT

public:
	static UpdateCheck &instance();
	// At most once per day, and only if enabled in Settings. 'force' skips
	// the daily limit (after the beta setting changed).
	void checkIfDue(bool force = false);
	bool betaUpdates() const;
	void setBetaUpdates(bool on);
	const QString &latestTag() const { return latestTag_; }
	const QString &releaseUrl() const { return releaseUrl_; }
	bool hasUpdate() const { return !latestTag_.isEmpty(); }
	bool checking() const { return checking_; }
	// The running version, as the dock and Settings show it ("0.2.0").
	static QString currentVersion();
	// "0.2.1" for "v0.2.1".
	static QString displayVersion(const QString &tag);

signals:
	void updateAvailable(const QString &tag, const QString &url);
	void checked(); // a check finished (with or without an update)

private:
	UpdateCheck() = default;
	void setLatest(const QString &tag);
	QString latestTag_;
	QString releaseUrl_;
	bool checking_ = false;
};

} // namespace blufox
