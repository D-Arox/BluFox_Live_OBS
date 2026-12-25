// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock_routes.hpp"

#include "../core/url.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

namespace blufox {

namespace {

constexpr int kCategoriesMax = 20;
constexpr int kHighlightsMax = 20;

QJsonObject parseObject(const QByteArray &body)
{
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	return doc.isObject() ? doc.object() : QJsonObject();
}

QByteArray compact(const QJsonObject &o)
{
	return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::string str(const QJsonValue &v, int max)
{
	return v.isString() ? v.toString().left(max).toStdString() : std::string();
}

QString qstr(const QJsonValue &v, int max)
{
	if (!v.isString())
		return QString();
	QString s = v.toString().left(max);
	// No control characters on screen.
	for (QChar &c : s)
		if (c.unicode() < 0x20 || c.unicode() == 0x7f)
			c = QLatin1Char(' ');
	return s.trimmed();
}

int intOr(const QJsonValue &v, int fallback = -1)
{
	if (!v.isDouble())
		return fallback;
	const double d = v.toDouble();
	if (d < -2147483647.0 || d > 2147483647.0)
		return fallback;
	return static_cast<int>(d);
}

int64_t msOr(const QJsonValue &v)
{
	if (!v.isDouble())
		return 0;
	const double d = v.toDouble();
	return d > 0 && d < 9.0e15 ? static_cast<int64_t>(d) : 0;
}

int64_t isoMs(const QJsonValue &v)
{
	if (!v.isString())
		return 0;
	const QDateTime t = QDateTime::fromString(v.toString().left(40), Qt::ISODateWithMs);
	return t.isValid() ? t.toMSecsSinceEpoch() : 0;
}

bool asciiIdChars(const QString &id, int max, bool allowUnderscore)
{
	if (id.isEmpty() || id.size() > max)
		return false;
	for (const QChar c : id) {
		const ushort u = c.unicode();
		const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
				u == '-' || (allowUnderscore && u == '_');
		if (!ok)
			return false;
	}
	return true;
}

bool digitsOnly(const QString &s, int max)
{
	if (s.isEmpty() || s.size() > max)
		return false;
	for (const QChar c : s)
		if (c.unicode() < '0' || c.unicode() > '9')
			return false;
	return true;
}

QueueEntry parseEntry(const QJsonObject &o)
{
	QueueEntry e;
	e.qid = str(o["qid"], 40);
	e.eventId = str(o["eventId"], 120);
	e.kind = parseAlertKind(str(o["kind"], 16));
	e.platform = parseAlertPlatform(str(o["platform"], 16));
	const QJsonObject user = o["user"].toObject();
	e.userLogin = str(user["login"], 64);
	e.userName = str(user["name"], 64);
	if (e.userName.empty())
		e.userName = e.userLogin;
	e.label = str(o["label"], 200);
	const QJsonObject d = o["detail"].toObject();
	e.tier = str(d["tier"], 16);
	e.months = intOr(d["months"]);
	e.viewers = intOr(d["viewers"]);
	e.bits = intOr(d["bits"]);
	e.amount = intOr(d["amount"]);
	e.amountText = str(d["amountText"], 32);
	e.reward = str(d["reward"], 64);
	e.game = str(d["game"], 140);
	// Raid context from BluFox's raid history (real Twitch raids only).
	if (e.kind == AlertKind::Raid && d["raidsBefore"].isDouble()) {
		e.raidsBefore = qBound(0, intOr(d["raidsBefore"], 0), 100000);
		e.lastRaidAt = msOr(d["lastRaidAt"]);
	}
	e.message = str(o["message"], 300);
	e.durationMs = msOr(o["durationMs"]);
	e.enqueuedAt = msOr(o["enqueuedAt"]);
	e.startedAt = msOr(o["startedAt"]);
	e.endedAt = msOr(o["endedAt"]);
	e.etaMs = o["etaMs"].isDouble() ? static_cast<int64_t>(o["etaMs"].toDouble()) : -1;
	e.test = o["test"].toBool();
	e.replay = o["replay"].toBool();
	return e;
}

std::vector<QueueEntry> parseEntries(const QJsonValue &v)
{
	std::vector<QueueEntry> out;
	for (const QJsonValue &item : v.toArray()) {
		if (int(out.size()) >= kQueueMaxEntries)
			break;
		if (item.isObject())
			out.push_back(parseEntry(item.toObject()));
	}
	return out;
}

QJsonArray toArray(const std::vector<std::string> &items)
{
	QJsonArray a;
	for (const std::string &s : items)
		a.append(QString::fromStdString(s));
	return a;
}

std::optional<PollState> parsePoll(const QJsonValue &v, const char *listKey, bool lockedToo)
{
	for (const QJsonValue &item : v.toArray()) {
		const QJsonObject o = item.toObject();
		const QString status = qstr(o["status"], 16);
		if (status != QLatin1String("ACTIVE") && !(lockedToo && status == QLatin1String("LOCKED")))
			continue;
		PollState p;
		p.id = qstr(o["id"], 80);
		if (!isTwitchObjectId(p.id))
			continue;
		p.title = qstr(o["title"], 60);
		p.status = status;
		for (const QJsonValue &c : o[QLatin1String(listKey)].toArray()) {
			if (p.choices.size() >= 10)
				break;
			const QJsonObject co = c.toObject();
			PollState::Choice choice;
			choice.id = qstr(co["id"], 80);
			choice.title = qstr(co["title"], 25);
			if (isTwitchObjectId(choice.id) && !choice.title.isEmpty())
				p.choices.push_back(choice);
		}
		return p;
	}
	return std::nullopt;
}

} // namespace

QString routeErrorCode(const QByteArray &body)
{
	const QJsonObject o = parseObject(body);
	const QString code = o["code"].toString().left(40);
	return asciiIdChars(code, 40, true) ? code : QString();
}

bool parseQueueView(const QByteArray &body, int64_t receivedAt, QueueView &out)
{
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	if (!doc.isObject())
		return false;
	const QJsonObject o = doc.object();
	QueueView v;
	v.valid = true;
	v.rev = msOr(o["rev"]);
	v.serverNow = msOr(o["serverNow"]);
	v.receivedAt = receivedAt;
	v.paused = o["paused"].toBool();
	v.brb = o["brb"].toBool();
	v.obsOpen = qMax(0, intOr(o["obsOpen"], 0));
	if (o["now"].isObject())
		v.now = parseEntry(o["now"].toObject());
	v.next = parseEntries(o["next"]);
	v.waiting = qMax(int(v.next.size()), intOr(o["waiting"], 0));
	v.played = parseEntries(o["played"]);
	if (v.serverNow <= 0)
		v.serverNow = v.receivedAt;
	out = v;
	return true;
}

// --- stream info -----------------------------------------------------------------

bool isBoxArtTemplate(const QString &url)
{
	if (url.isEmpty() || url.size() > 300 || !url.contains(QLatin1String("{width}x{height}")))
		return false;
	return isAllowedHttpsUrl(boxArtUrl(url.toStdString(), 72, 96), imageAllowlist());
}

QVector<CategoryResult> parseCategories(const QByteArray &body)
{
	QVector<CategoryResult> out;
	QSet<QString> seen;
	for (const QJsonValue &item : parseObject(body)["results"].toArray()) {
		if (out.size() >= kCategoriesMax)
			break;
		const QJsonObject o = item.toObject();
		CategoryResult r;
		r.id = o["id"].toString();
		r.name = qstr(o["name"], 140);
		if (!digitsOnly(r.id, 20) || r.name.isEmpty() || seen.contains(r.id))
			continue;
		seen.insert(r.id);
		const QString art = o["boxArtUrl"].toString();
		if (isBoxArtTemplate(art))
			r.boxArtUrl = art;
		r.viewers = o["viewers"].isDouble() ? qMax(0, intOr(o["viewers"], 0)) : -1;
		out.push_back(r);
	}
	return out;
}

QString categoryQuery(const QString &text)
{
	const QString q = text.simplified().left(100);
	if (q.size() < 2)
		return QString();
	return QString::fromLatin1(QUrl::toPercentEncoding(q));
}

QString cleanTag(const QString &text)
{
	QString out;
	for (const QChar c : text) {
		if (c.isLetterOrNumber())
			out += c;
		if (out.size() >= kTagMax)
			break;
	}
	return out;
}

QByteArray streamInfoBody(const StreamInfoUpdate &u)
{
	QJsonObject o;
	const QString title = u.title.simplified().left(kTitleMax);
	if (!title.isEmpty())
		o["title"] = title;
	if (!u.categoryId.isEmpty()) {
		if (!digitsOnly(u.categoryId, 20))
			return QByteArray();
		o["categoryId"] = u.categoryId;
	}
	if (u.tagsChanged) {
		QJsonArray tags;
		QSet<QString> seen;
		for (const QString &t : u.tags) {
			const QString tag = cleanTag(t);
			if (tag.isEmpty() || seen.contains(tag.toLower()) || tags.size() >= kTagsMax)
				continue;
			seen.insert(tag.toLower());
			tags.append(tag);
		}
		o["tags"] = tags;
	}
	if (o.isEmpty())
		return QByteArray();
	QJsonArray platforms;
	for (const QString &p : u.platforms) {
		if ((p == QLatin1String("twitch") || p == QLatin1String("youtube") || p == QLatin1String("kick")) &&
		    !platforms.contains(p))
			platforms.append(p);
	}
	if (platforms.isEmpty())
		return QByteArray();
	o["platforms"] = platforms;
	return compact(o);
}

StreamInfoResult parseStreamInfoResult(const QByteArray &body)
{
	StreamInfoResult r;
	const QJsonObject o = parseObject(body);
	r.ok = o["ok"].toBool();
	const QJsonObject results = o["results"].toObject();
	for (const char *p : {"twitch", "youtube", "kick"}) {
		const QString key = QString::fromLatin1(p);
		const QString code = results[key].toString().left(40);
		if (asciiIdChars(code, 40, true))
			r.results.insert(key, code);
	}
	return r;
}

// --- chat modes ---------------------------------------------------------------------

ChatModes parseChatModes(const QByteArray &body)
{
	ChatModes m;
	const QJsonObject o = parseObject(body);
	if (!o["followersOnly"].isBool() || !o["emoteOnly"].isBool())
		return m;
	m.valid = true;
	m.followersOnly = o["followersOnly"].toBool();
	m.emoteOnly = o["emoteOnly"].toBool();
	m.followersOnlyMinutes = m.followersOnly ? qBound(-1, intOr(o["followersOnlyMinutes"]), 129600) : -1;
	return m;
}

QByteArray chatModesBody(std::optional<bool> followersOnly, std::optional<int> followersOnlyMinutes,
			 std::optional<bool> emoteOnly)
{
	QJsonObject o;
	if (followersOnly)
		o["followersOnly"] = *followersOnly;
	if (followersOnlyMinutes && (!followersOnly || *followersOnly))
		o["followersOnlyMinutes"] = qBound(0, *followersOnlyMinutes, 129600);
	if (emoteOnly)
		o["emoteOnly"] = *emoteOnly;
	return o.isEmpty() ? QByteArray() : compact(o);
}

// --- the chat window ----------------------------------------------------------------

QString cleanChatText(const QString &text)
{
	QString t = text.simplified();
	if (t.size() > kChatSendMax) {
		t = t.left(kChatSendMax);
		// Never half of a surrogate pair.
		if (!t.isEmpty() && t.back().isHighSurrogate())
			t.chop(1);
	}
	return t.trimmed();
}

QByteArray chatSendBody(const QString &text)
{
	const QString t = cleanChatText(text);
	if (t.isEmpty())
		return QByteArray();
	QJsonObject o;
	o["text"] = t;
	o["platform"] = QStringLiteral("twitch");
	return compact(o);
}

bool isChatMessageId(const QString &id)
{
	return asciiIdChars(id, 80, false);
}

QByteArray chatModerateBody(const QString &platform, ModAction action, const QString &messageId, int seconds)
{
	if (!isChatMessageId(messageId) || platform != QLatin1String("twitch"))
		return QByteArray();
	QJsonObject o;
	o["platform"] = platform;
	o["messageId"] = messageId;
	switch (action) {
	case ModAction::Delete:
		o["action"] = QStringLiteral("delete");
		break;
	case ModAction::Timeout:
		o["action"] = QStringLiteral("timeout");
		o["seconds"] = qBound(1, seconds, 1209600);
		break;
	case ModAction::Ban:
		o["action"] = QStringLiteral("ban");
		break;
	}
	return compact(o);
}

// --- after the stream -----------------------------------------------------------------

QByteArray highlightsBody(const QVector<Highlight> &moments)
{
	QJsonArray list;
	for (const Highlight &h : moments) {
		if (list.size() >= kHighlightsMax)
			break;
		if (h.kind != QLatin1String("marker") && h.kind != QLatin1String("clip") &&
		    h.kind != QLatin1String("raid"))
			continue;
		const QString title = h.title.simplified().left(kTitleMax);
		if (title.isEmpty() || h.at <= 0)
			continue;
		QJsonObject o;
		o["kind"] = h.kind;
		o["at"] = static_cast<double>(h.at);
		o["title"] = title;
		list.append(o);
	}
	if (list.isEmpty())
		return QByteArray();
	QJsonObject o;
	o["moments"] = list;
	return compact(o);
}

QString parseHighlightsUrl(const QByteArray &body)
{
	const QString url = parseObject(body)["messageUrl"].toString();
	if (url.size() > 200 || !url.startsWith(QLatin1String("https://discord.com/channels/")))
		return QString();
	const QString rest = url.mid(29);
	const QStringList parts = rest.split(QLatin1Char('/'));
	if (parts.size() != 3)
		return QString();
	for (const QString &p : parts)
		if (!digitsOnly(p, 20))
			return QString();
	return url;
}

ServerRecap parseRecap(const QByteArray &body)
{
	ServerRecap r;
	const QJsonObject o = parseObject(body);
	r.sessionId = qstr(o["sessionId"], 64);
	r.startedAt = isoMs(o["startedAt"]);
	if (r.sessionId.isEmpty() || r.startedAt <= 0)
		return r;
	r.valid = true;
	r.live = o["live"].toBool();
	r.endedAt = isoMs(o["endedAt"]);
	r.peakViewers = o["peakViewers"].isDouble() ? qMax(0, intOr(o["peakViewers"], 0)) : -1;
	r.follows = qMax(0, intOr(o["follows"], 0));
	r.subs = qMax(0, intOr(o["subs"], 0));
	r.bits = qMax(0, intOr(o["bits"], 0));
	r.raids = qMax(0, intOr(o["raids"], 0));
	r.clips = qMax(0, intOr(o["clips"], 0));
	if (o["tips"].isObject()) {
		const QJsonObject t = o["tips"].toObject();
		r.tipsKnown = true;
		r.tipsCount = qMax(0, intOr(t["count"], 0));
		r.tipsAmount = qstr(t["amountText"], 32);
	}
	return r;
}

bool recapMatches(const ServerRecap &r, int64_t streamStartedAt)
{
	if (!r.valid || streamStartedAt <= 0)
		return false;
	const int64_t diff = r.startedAt > streamStartedAt ? r.startedAt - streamStartedAt
							   : streamStartedAt - r.startedAt;
	return diff <= 10 * 60 * 1000;
}

// --- quick actions --------------------------------------------------------------------

QByteArray pollBody(const PollSettings &s)
{
	if (!pollReady(s))
		return QByteArray();
	QJsonObject o;
	o["title"] = QString::fromStdString(cutText(s.title, kPollTitleMax));
	std::vector<std::string> choices;
	for (const std::string &c : s.choices)
		if (int(choices.size()) < kPollChoicesMax)
			choices.push_back(cutText(c, kChoiceMax));
	o["choices"] = toArray(choices);
	o["duration"] = clampPollSeconds(s.seconds);
	return compact(o);
}

QByteArray predictionBody(const PredictionSettings &s)
{
	if (!predictionReady(s))
		return QByteArray();
	QJsonObject o;
	o["title"] = QString::fromStdString(cutText(s.title, kPredictionTitleMax));
	std::vector<std::string> outcomes;
	for (const std::string &c : s.outcomes)
		if (int(outcomes.size()) < kPredictionOutcomesMax)
			outcomes.push_back(cutText(c, kChoiceMax));
	o["outcomes"] = toArray(outcomes);
	o["window"] = clampPredictionSeconds(s.seconds);
	return compact(o);
}

QByteArray giveawayStartBody(const GiveawaySettings &s)
{
	if (!giveawayReady(s))
		return QByteArray();
	QJsonObject o;
	o["prize"] = QString::fromStdString(cutText(s.prize, kGiveawayPrizeMax));
	o["keyword"] = QString::fromStdString(cutText(s.keyword, kGiveawayKeywordMax));
	const int minutes = clampGiveawayMinutes(s.minutes);
	o["minutes"] = minutes > 0 ? QJsonValue(minutes) : QJsonValue(QJsonValue::Null);
	o["winners"] = clampGiveawayWinners(s.winners);
	o["who"] = QString::fromLatin1(giveawayWhoId(s.who));
	return compact(o);
}

bool isTwitchObjectId(const QString &id)
{
	return asciiIdChars(id, 80, false);
}

PollsState parsePollsState(const QByteArray &body)
{
	PollsState s;
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	if (!doc.isObject())
		return s;
	const QJsonObject o = doc.object();
	s.valid = true;
	s.canManage = o["canManage"].toBool();
	s.poll = parsePoll(o["polls"], "choices", false);
	s.prediction = parsePoll(o["predictions"], "outcomes", true);
	return s;
}

GiveawayState parseGiveaway(const QByteArray &body)
{
	GiveawayState g;
	const QJsonDocument doc = QJsonDocument::fromJson(body);
	if (!doc.isObject())
		return g;
	g.valid = true;
	const QJsonObject live = doc.object()["live"].toObject();
	if (live.isEmpty())
		return g;
	const QString status = live["status"].toString();
	if (status != QLatin1String("open") && status != QLatin1String("closed"))
		return g;
	g.running = true;
	g.open = status == QLatin1String("open");
	g.prize = qstr(live["prize"], kGiveawayPrizeMax);
	g.keyword = qstr(live["keyword"], kGiveawayKeywordMax);
	g.entrants = qMax(0, intOr(live["entrants"], 0));
	g.winnersWanted = clampGiveawayWinners(intOr(live["winnersWanted"], 1));
	for (const QJsonValue &w : live["winners"].toArray()) {
		if (g.winners.size() >= 10)
			break;
		const QString name = qstr(w, 64);
		if (!name.isEmpty())
			g.winners << name;
	}
	return g;
}

bool parseShieldActive(const QByteArray &body, bool *active)
{
	const QJsonObject o = parseObject(body);
	if (!o["active"].isBool())
		return false;
	if (active)
		*active = o["active"].toBool();
	return true;
}

QByteArray raidBody(const QString &login)
{
	const std::string clean = cleanTwitchLogin(login.toStdString());
	if (clean.empty())
		return QByteArray();
	QJsonObject o;
	o["login"] = QString::fromStdString(clean);
	return compact(o);
}

GoalProgress parseGoal(const QByteArray &body)
{
	GoalProgress g;
	const QJsonObject goal = parseObject(body)["goal"].toObject();
	if (!goal["current"].isDouble() || !goal["target"].isDouble())
		return g;
	g.valid = true;
	g.current = qMax(0, intOr(goal["current"], 0));
	g.target = qMax(0, intOr(goal["target"], 0));
	return g;
}

bool isOverlayId(const QString &id)
{
	return asciiIdChars(id, 40, true);
}

} // namespace blufox
