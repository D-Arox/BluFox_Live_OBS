// SPDX-License-Identifier: GPL-2.0-or-later
// The dock routes: what the dock sends (cut to BluFox's limits) and how it
// reads the answers (strictly, links only from their allowlists).
#include "check.hpp"

#include "dock_routes.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace blufox;

namespace {

QJsonObject obj(const QByteArray &body)
{
	return QJsonDocument::fromJson(body).object();
}

QByteArray q(const char *json)
{
	return QByteArray(json);
}

void testErrors()
{
	CHECK(routeErrorCode(q(R"({"error":"Song requests are off","code":"songs_off"})")) ==
	      QLatin1String("songs_off"));
	CHECK(routeErrorCode(q(R"({"error":"insufficient_scope"})")).isEmpty());
	CHECK(routeErrorCode(q(R"({"code":"<b>x</b>"})")).isEmpty());
	CHECK(routeErrorCode(q("not json")).isEmpty());
}

void testQueueRaidContext()
{
	const QByteArray body = q(R"({"rev":4,"serverNow":1767000000000,"paused":false,"brb":false,"obsOpen":1,
		"now":{"qid":"q1234567","eventId":"e1","kind":"raid","platform":"twitch",
		       "user":{"id":"1","login":"mira_plays","name":"mira_plays","avatar":null},"label":"mira_plays raided with 342",
		       "detail":{"viewers":342,"game":"Valorant","raidsBefore":1,"lastRaidAt":1759300000000},
		       "message":null,"tts":false,"level":null,"durationMs":8000,"enqueuedAt":1766999990000,
		       "startedAt":1766999995000,"endsAt":1767000003000,"endedAt":null,"end":null,"etaMs":null,"test":false,"replay":false},
		"next":[{"qid":"q7654321","eventId":"e2","kind":"raid","platform":"twitch","user":{"login":"x","name":"X"},
		        "detail":{"viewers":3},"test":true}],
		"waiting":1,"played":[]})");
	QueueView v;
	CHECK(parseQueueView(body, 1767000000500, v));
	CHECK(v.valid && v.now.has_value());
	CHECK_EQ(v.now->raidsBefore, 1);
	CHECK_EQ(v.now->lastRaidAt, int64_t(1759300000000));
	CHECK_EQ(v.now->viewers, 342);
	CHECK_EQ(v.now->game, std::string("Valorant"));
	// No raid history on a test: unknown, not zero.
	CHECK_EQ(int(v.next.size()), 1);
	CHECK_EQ(v.next[0].raidsBefore, -1);
	CHECK_EQ(v.next[0].lastRaidAt, int64_t(0));
	CHECK_EQ(v.receivedAt, int64_t(1767000000500));
	// raidsBefore on another kind is ignored.
	QueueView f;
	CHECK(parseQueueView(q(R"({"now":{"qid":"q1","kind":"follow","detail":{"raidsBefore":3}}})"), 1, f));
	CHECK_EQ(f.now->raidsBefore, -1);
	QueueView bad;
	CHECK(!parseQueueView(q("[]"), 1, bad));
}

void testCategories()
{
	const QByteArray body = q(R"({"results":[
		{"id":"516575","name":"VALORANT","boxArtUrl":"https://static-cdn.jtvnw.net/ttv-boxart/516575-{width}x{height}.jpg","viewers":null},
		{"id":"516575","name":"repeat","boxArtUrl":null,"viewers":null},
		{"id":"509658","name":"Just Chatting","boxArtUrl":"https://evil.example/{width}x{height}.jpg","viewers":12},
		{"id":"abc","name":"Bad id","boxArtUrl":null},
		{"id":"1","name":"","boxArtUrl":null},
		{"id":"2","name":"No template","boxArtUrl":"https://static-cdn.jtvnw.net/ttv-boxart/2-52x72.jpg"}]})");
	const QVector<CategoryResult> r = parseCategories(body);
	CHECK_EQ(int(r.size()), 3);
	CHECK(r[0].name == QLatin1String("VALORANT"));
	CHECK(!r[0].boxArtUrl.isEmpty());
	CHECK_EQ(r[0].viewers, -1);
	CHECK(r[1].boxArtUrl.isEmpty()); // not Twitch's CDN
	CHECK_EQ(r[1].viewers, 12);
	CHECK(r[2].boxArtUrl.isEmpty()); // no size template
	CHECK(parseCategories(q("{}")).isEmpty());

	CHECK(categoryQuery(QStringLiteral(" v ")).isEmpty());
	CHECK(categoryQuery(QStringLiteral("va")) == QLatin1String("va"));
	CHECK(categoryQuery(QStringLiteral("just  chatting&x=1")) == QLatin1String("just%20chatting%26x%3D1"));
	CHECK_EQ(int(categoryQuery(QString(300, QLatin1Char('a'))).size()), 100);
}

void testStreamInfo()
{
	StreamInfoUpdate u;
	CHECK(streamInfoBody(u).isEmpty()); // nothing to change
	u.title = QStringLiteral("  Ranked   grind  ");
	CHECK(streamInfoBody(u).isEmpty()); // no platform
	u.platforms = {QStringLiteral("twitch"), QStringLiteral("youtube"), QStringLiteral("twitch"),
		       QStringLiteral("trovo")};
	u.categoryId = QStringLiteral("516575");
	u.tags = {QStringLiteral("English"), QStringLiteral("Ranked!"), QStringLiteral("english"), QString(),
		  QStringLiteral("Wettkampf\u00fcbung")};
	u.tagsChanged = true;
	QJsonObject o = obj(streamInfoBody(u));
	CHECK(o["title"].toString() == QLatin1String("Ranked grind"));
	CHECK(o["categoryId"].toString() == QLatin1String("516575"));
	const QJsonArray tags = o["tags"].toArray();
	CHECK_EQ(int(tags.size()), 3);
	CHECK(tags[1].toString() == QLatin1String("Ranked"));
	CHECK(tags[2].toString() == QStringLiteral("Wettkampf\u00fcbung"));
	CHECK_EQ(int(o["platforms"].toArray().size()), 2);
	// Tags not touched are not sent; a bad category id sends nothing.
	u.tagsChanged = false;
	CHECK(!obj(streamInfoBody(u)).contains(QStringLiteral("tags")));
	u.categoryId = QStringLiteral("12a");
	CHECK(streamInfoBody(u).isEmpty());
	// Only tags, emptied: an empty list clears them.
	StreamInfoUpdate t;
	t.platforms = {QStringLiteral("twitch")};
	t.tagsChanged = true;
	CHECK_EQ(int(obj(streamInfoBody(t))["tags"].toArray().size()), 0);
	CHECK(cleanTag(QStringLiteral("hello world 123456789012345678901")) ==
	      QLatin1String("helloworld123456789012345"));

	const StreamInfoResult r = parseStreamInfoResult(
		q(R"({"ok":false,"results":{"twitch":"ok","youtube":"not_supported","kick":"<x>"},"errors":{}})"));
	CHECK(!r.ok);
	CHECK(r.results.value(QStringLiteral("twitch")) == QLatin1String("ok"));
	CHECK(r.results.value(QStringLiteral("youtube")) == QLatin1String("not_supported"));
	CHECK(!r.results.contains(QStringLiteral("kick")));
}

void testChatModes()
{
	ChatModes m = parseChatModes(q(R"({"followersOnly":true,"followersOnlyMinutes":10,"emoteOnly":false})"));
	CHECK(m.valid && m.followersOnly && !m.emoteOnly);
	CHECK_EQ(m.followersOnlyMinutes, 10);
	m = parseChatModes(q(R"({"followersOnly":false,"followersOnlyMinutes":null,"emoteOnly":true})"));
	CHECK(m.valid && !m.followersOnly && m.emoteOnly);
	CHECK_EQ(m.followersOnlyMinutes, -1);
	CHECK(!parseChatModes(q(R"({"error":"Twitch did not answer","code":"twitch"})")).valid);

	CHECK(chatModesBody(std::nullopt, std::nullopt, std::nullopt).isEmpty());
	QJsonObject o = obj(chatModesBody(true, 10, std::nullopt));
	CHECK(o["followersOnly"].toBool() && o["followersOnlyMinutes"].toInt() == 10 && !o.contains("emoteOnly"));
	o = obj(chatModesBody(false, 10, false));
	CHECK(!o["followersOnly"].toBool() && !o.contains("followersOnlyMinutes") && o.contains("emoteOnly"));
	o = obj(chatModesBody(std::nullopt, std::nullopt, true));
	CHECK(o.size() == 1 && o["emoteOnly"].toBool());
}

void testChatWindow()
{
	CHECK(chatSendBody(QStringLiteral("   ")).isEmpty());
	QJsonObject o = obj(chatSendBody(QStringLiteral("  gg \n  wp ")));
	CHECK(o["text"].toString() == QLatin1String("gg wp"));
	CHECK(o["platform"].toString() == QLatin1String("twitch"));
	CHECK_EQ(int(cleanChatText(QString(600, QLatin1Char('x'))).size()), kChatSendMax);
	// Cut before a character that takes two UTF-16 units.
	const QString emoji = QString(kChatSendMax - 1, QLatin1Char('x')) + QStringLiteral("\U0001F600");
	CHECK_EQ(int(cleanChatText(emoji).size()), kChatSendMax - 1);

	o = obj(chatModerateBody(QStringLiteral("twitch"), ModAction::Timeout, QStringLiteral("abc-123"), 600));
	CHECK(o["action"].toString() == QLatin1String("timeout"));
	CHECK(o["messageId"].toString() == QLatin1String("abc-123"));
	CHECK_EQ(o["seconds"].toInt(), 600);
	o = obj(chatModerateBody(QStringLiteral("twitch"), ModAction::Delete, QStringLiteral("abc"), 600));
	CHECK(o["action"].toString() == QLatin1String("delete") && !o.contains("seconds"));
	o = obj(chatModerateBody(QStringLiteral("twitch"), ModAction::Ban, QStringLiteral("abc")));
	CHECK(o["action"].toString() == QLatin1String("ban"));
	CHECK(chatModerateBody(QStringLiteral("youtube"), ModAction::Ban, QStringLiteral("abc")).isEmpty());
	CHECK(chatModerateBody(QStringLiteral("twitch"), ModAction::Ban, QStringLiteral("a b")).isEmpty());
	CHECK(chatModerateBody(QStringLiteral("twitch"), ModAction::Ban, QString()).isEmpty());
}

void testAfterStream()
{
	QVector<Highlight> list;
	CHECK(highlightsBody(list).isEmpty());
	list.push_back({QStringLiteral("marker"), 1767000000000, QStringLiteral("Clutch 1v4")});
	list.push_back({QStringLiteral("raid"), 1767000100000, QStringLiteral("Raid from mira_plays")});
	list.push_back({QStringLiteral("hype"), 1767000200000, QStringLiteral("unknown kind")});
	list.push_back({QStringLiteral("clip"), 0, QStringLiteral("no time")});
	QJsonObject o = obj(highlightsBody(list));
	const QJsonArray moments = o["moments"].toArray();
	CHECK_EQ(int(moments.size()), 2);
	CHECK(moments[0].toObject()["kind"].toString() == QLatin1String("marker"));
	CHECK(moments[1].toObject()["at"].toDouble() == 1767000100000.0);
	QVector<Highlight> many(30, Highlight{QStringLiteral("marker"), 5, QStringLiteral("x")});
	CHECK_EQ(int(obj(highlightsBody(many))["moments"].toArray().size()), 20);

	CHECK(parseHighlightsUrl(
		      q(R"({"ok":true,"channelId":"2","messageUrl":"https://discord.com/channels/1/2/3"})")) ==
	      QLatin1String("https://discord.com/channels/1/2/3"));
	CHECK(parseHighlightsUrl(q(R"({"messageUrl":"https://evil.example/channels/1/2/3"})")).isEmpty());
	CHECK(parseHighlightsUrl(q(R"({"messageUrl":"https://discord.com/channels/1/2/x"})")).isEmpty());
	CHECK(parseHighlightsUrl(q(R"({"messageUrl":null})")).isEmpty());

	const ServerRecap r = parseRecap(q(R"({"sessionId":"s1","live":false,"startedAt":"2026-12-24T20:07:00.000Z",
		"endedAt":"2026-12-24T23:48:00.000Z","title":"t","game":"g","peakViewers":1612,"avgViewers":900,"messages":5,
		"chatters":4,"follows":87,"subs":14,"bits":4200,"raids":1,"clips":3,"tips":null})"));
	CHECK(r.valid && !r.live);
	CHECK_EQ(r.peakViewers, 1612);
	CHECK_EQ(r.follows, 87);
	CHECK_EQ(r.subs, 14);
	CHECK_EQ(r.bits, 4200);
	CHECK(!r.tipsKnown); // null: hide the tile
	CHECK(r.endedAt > r.startedAt);
	CHECK(recapMatches(r, r.startedAt + 3 * 60 * 1000));
	CHECK(!recapMatches(r, r.startedAt + 60 * 60 * 1000));
	const ServerRecap t = parseRecap(q(R"({"sessionId":"s2","startedAt":"2026-12-24T20:07:00Z","live":true,
		"endedAt":null,"peakViewers":null,"tips":{"count":3,"amountText":"\u20ac42.00"}})"));
	CHECK(t.valid && t.live && t.endedAt == 0);
	CHECK_EQ(t.peakViewers, -1);
	CHECK(t.tipsKnown && t.tipsCount == 3 && t.tipsAmount == QStringLiteral("\u20ac42.00"));
	CHECK(!parseRecap(q(R"({"error":"No stream measured yet","code":"not_found"})")).valid);
}

void testQuickActions()
{
	PollSettings p;
	CHECK(pollBody(p).isEmpty());
	p.title = "Next map?";
	p.choices = {"Ascent", "Bind", "Haven", "Lotus", "Split", "Pearl"};
	p.seconds = 5;
	QJsonObject o = obj(pollBody(p));
	CHECK(o["title"].toString() == QLatin1String("Next map?"));
	CHECK_EQ(int(o["choices"].toArray().size()), 5);
	CHECK_EQ(o["duration"].toInt(), 15);

	PredictionSettings pr;
	pr.title = "Do we win?";
	pr.outcomes = {"Yes"};
	CHECK(predictionBody(pr).isEmpty());
	pr.outcomes.push_back("No");
	pr.seconds = 99999;
	o = obj(predictionBody(pr));
	CHECK_EQ(int(o["outcomes"].toArray().size()), 2);
	CHECK_EQ(o["window"].toInt(), 1800);

	GiveawaySettings g;
	CHECK(giveawayStartBody(g).isEmpty()); // no prize
	g.prize = "Game key";
	o = obj(giveawayStartBody(g));
	CHECK(o["minutes"].isNull());
	CHECK(o["keyword"].toString() == QLatin1String("!join"));
	CHECK(o["who"].toString() == QLatin1String("everyone"));
	CHECK_EQ(o["winners"].toInt(), 1);
	g.minutes = 5;
	g.who = GiveawayWho::Subs;
	o = obj(giveawayStartBody(g));
	CHECK_EQ(o["minutes"].toInt(), 5);
	CHECK(o["who"].toString() == QLatin1String("subs"));

	const PollsState s = parsePollsState(q(R"({"configured":true,"connected":true,"canManage":true,
		"polls":[{"id":"p-1","title":"Next map?","status":"ACTIVE","choices":[{"id":"c-1","title":"Ascent"},{"id":"c-2","title":"Bind"}]},
		         {"id":"p-0","title":"old","status":"COMPLETED","choices":[]}],
		"predictions":[{"id":"r-1","title":"Win?","status":"LOCKED","outcomes":[{"id":"o-1","title":"Yes"},{"id":"o-2","title":"No"},{"id":"bad id","title":"x"}]}]})"));
	CHECK(s.valid && s.canManage);
	CHECK(s.poll.has_value() && s.poll->id == QLatin1String("p-1"));
	CHECK_EQ(int(s.poll->choices.size()), 2);
	CHECK(s.prediction.has_value() && s.prediction->status == QLatin1String("LOCKED"));
	CHECK_EQ(int(s.prediction->choices.size()), 2);
	const PollsState none = parsePollsState(
		q(R"({"canManage":false,"polls":[{"id":"p","status":"TERMINATED"}],"predictions":[]})"));
	CHECK(none.valid && !none.poll && !none.prediction && !none.canManage);

	GiveawayState gw = parseGiveaway(q(R"({"live":{"keyword":"!join","prize":"Game key","status":"open",
		"startedAt":"2026-12-24T20:00:00Z","endsAt":null,"who":"everyone","entrants":41,"winners":[],"skipped":0,
		"winnersWanted":2,"startedBy":"x"},"samples":[],"history":[],"templates":[],"settings":{}})"));
	CHECK(gw.valid && gw.running && gw.open);
	CHECK_EQ(gw.entrants, 41);
	CHECK_EQ(gw.winnersWanted, 2);
	gw = parseGiveaway(q(R"({"live":{"status":"closed","winners":["pixelpanda"],"winnersWanted":1}})"));
	CHECK(gw.running && !gw.open && gw.winners.size() == 1);
	gw = parseGiveaway(q(R"({"live":null,"history":[]})"));
	CHECK(gw.valid && !gw.running);

	bool active = false;
	CHECK(parseShieldActive(q(R"({"active":true,"lastActivatedAt":null})"), &active) && active);
	CHECK(!parseShieldActive(q(R"({"ok":true})"), &active));

	CHECK(obj(raidBody(QStringLiteral("@Mira_Plays")))["login"].toString() == QLatin1String("mira_plays"));
	CHECK(raidBody(QStringLiteral("not a login")).isEmpty());

	const GoalProgress goal = parseGoal(q(R"({"ok":true,"goal":{"current":41,"target":50}})"));
	CHECK(goal.valid && goal.current == 41 && goal.target == 50);
	CHECK(!parseGoal(q(R"({"ok":true})")).valid);
	CHECK(isOverlayId(QStringLiteral("goal_1-a")));
	CHECK(!isOverlayId(QStringLiteral("../x")));
}

} // namespace

int main()
{
	testErrors();
	testQueueRaidContext();
	testCategories();
	testStreamInfo();
	testChatModes();
	testChatWindow();
	testAfterStream();
	testQuickActions();
	TEST_MAIN_END();
}
