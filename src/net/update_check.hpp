// SPDX-License-Identifier: GPL-2.0-or-later
// Reads the tag of the latest GitHub release and, if it is newer, tells the
// dock. It never downloads or runs anything; the user gets a link.
#pragma once

#include <QObject>
#include <QString>

namespace blufox {

class UpdateCheck : public QObject {
	Q_OBJECT

public:
	static UpdateCheck &instance();
	void checkIfDue(); // at most once per day, and only if enabled in Settings
	const QString &latestTag() const { return latestTag_; }
	const QString &releaseUrl() const { return releaseUrl_; }

signals:
	void updateAvailable(const QString &tag, const QString &url);

private:
	UpdateCheck() = default;
	QString latestTag_;
	QString releaseUrl_;
};

} // namespace blufox
