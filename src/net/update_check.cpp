// SPDX-License-Identifier: GPL-2.0-or-later
#include "update_check.hpp"
#include "http_client.hpp"

#include "../core/url.hpp"
#include "../core/version.hpp"
#include "../multistream/config.hpp"

#include <plugin-support.h>

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

namespace blufox {

namespace {
constexpr const char *kLatestReleaseUrl = "https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases/latest";
}

UpdateCheck &UpdateCheck::instance()
{
	static UpdateCheck *check = new UpdateCheck();
	return *check;
}

void UpdateCheck::checkIfDue()
{
	Config &cfg = Config::instance();
	if (!cfg.updateCheckEnabled)
		return;
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (now - cfg.lastUpdateCheck < 24 * 3600 && cfg.lastUpdateCheck <= now) {
		if (!cfg.lastSeenTag.isEmpty() && isUpdateAvailable(PLUGIN_VERSION, cfg.lastSeenTag.toStdString())) {
			latestTag_ = cfg.lastSeenTag;
			releaseUrl_ = QString::fromStdString(releasePageUrl(latestTag_.toStdString()));
			emit updateAvailable(latestTag_, releaseUrl_);
		}
		return;
	}

	HttpRequest req;
	req.url = kLatestReleaseUrl;
	req.accept = "application/vnd.github+json";
	req.allowlist = updateCheckAllowlist();
	HttpClient::instance().send(std::move(req), this, [this](const HttpResponse &r) {
		Config &c = Config::instance();
		c.lastUpdateCheck = QDateTime::currentSecsSinceEpoch();
		if (r.status != 200) {
			c.save();
			return;
		}
		const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(r.body));
		// Only the tag is read. The link is built locally from it.
		const QString tag = doc.object().value("tag_name").toString().left(64);
		if (!isSafeReleaseTag(tag.toStdString())) {
			c.save();
			return;
		}
		c.lastSeenTag = tag;
		c.save();
		if (isUpdateAvailable(PLUGIN_VERSION, tag.toStdString())) {
			latestTag_ = tag;
			releaseUrl_ = QString::fromStdString(releasePageUrl(tag.toStdString()));
			emit updateAvailable(latestTag_, releaseUrl_);
		}
	});
}

} // namespace blufox
