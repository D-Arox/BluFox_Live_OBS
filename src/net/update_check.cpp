// SPDX-License-Identifier: GPL-2.0-or-later
#include "update_check.hpp"
#include "http_client.hpp"

#include "../core/update.hpp"
#include "../core/url.hpp"
#include "../core/version.hpp"
#include "../multistream/config.hpp"

#include <plugin-support.h>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <vector>

namespace blufox {

namespace {
// The newest releases first; ten is plenty to find the newest stable one
// behind a run of betas.
constexpr const char *kReleasesUrl = "https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases?per_page=10";
} // namespace

UpdateCheck &UpdateCheck::instance()
{
	static UpdateCheck *check = new UpdateCheck();
	return *check;
}

QString UpdateCheck::currentVersion()
{
	return QString::fromUtf8(PLUGIN_VERSION);
}

QString UpdateCheck::displayVersion(const QString &tag)
{
	return tag.startsWith(QLatin1Char('v')) || tag.startsWith(QLatin1Char('V')) ? tag.mid(1) : tag;
}

bool UpdateCheck::betaUpdates() const
{
	const int choice = Config::instance().betaUpdates;
	if (choice < 0)
		return defaultBetaUpdates(PLUGIN_VERSION);
	return choice > 0;
}

void UpdateCheck::setBetaUpdates(bool on)
{
	Config &cfg = Config::instance();
	cfg.betaUpdates = on ? 1 : 0;
	cfg.save();
	checkIfDue(true);
}

void UpdateCheck::setLatest(const QString &tag)
{
	if (tag.isEmpty() || !isUpdateAvailable(PLUGIN_VERSION, tag.toStdString(), betaUpdates())) {
		latestTag_.clear();
		releaseUrl_.clear();
		return;
	}
	latestTag_ = tag;
	releaseUrl_ = QString::fromStdString(releasePageUrl(tag.toStdString()));
	emit updateAvailable(latestTag_, releaseUrl_);
}

void UpdateCheck::checkIfDue(bool force)
{
	Config &cfg = Config::instance();
	if (!cfg.updateCheckEnabled || checking_)
		return;
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (!force && now - cfg.lastUpdateCheck < 24 * 3600 && cfg.lastUpdateCheck <= now) {
		setLatest(cfg.lastSeenTag);
		emit checked();
		return;
	}

	HttpRequest req;
	req.url = kReleasesUrl;
	req.accept = "application/vnd.github+json";
	req.allowlist = updateCheckAllowlist();
	checking_ = true;
	HttpClient::instance().send(std::move(req), this, [this](const HttpResponse &r) {
		checking_ = false;
		Config &c = Config::instance();
		c.lastUpdateCheck = QDateTime::currentSecsSinceEpoch();
		if (r.status != 200) {
			c.save();
			emit checked();
			return;
		}
		// Only tags, flags and asset names are read. Links are built locally.
		const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(r.body));
		std::vector<ReleaseInfo> releases;
		for (const QJsonValue &v : doc.array()) {
			const QJsonObject o = v.toObject();
			ReleaseInfo info;
			info.tag = o.value("tag_name").toString().left(64).toStdString();
			info.prerelease = o.value("prerelease").toBool(true);
			info.draft = o.value("draft").toBool(false);
			releases.push_back(std::move(info));
		}
		const auto pick = pickUpdate(PLUGIN_VERSION, releases, betaUpdates());
		c.lastSeenTag = pick ? QString::fromStdString(releases[*pick].tag) : QString();
		c.save();
		setLatest(c.lastSeenTag);
		emit checked();
	});
}

} // namespace blufox
