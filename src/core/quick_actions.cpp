// SPDX-License-Identifier: GPL-2.0-or-later
#include "quick_actions.hpp"

#include <algorithm>
#include <cstdlib>

namespace blufox {

namespace {

constexpr std::array<QuickActionInfo, kQuickActionCount> kCatalog = {{
	{QuickAction::Marker, "marker", "bookmark", "Action.Marker", ActionRuns::BluFox},
	{QuickAction::Clip, "clip", "scissors", "Action.Clip", ActionRuns::BluFox},
	{QuickAction::RunAd, "ad", "dollar", "Action.RunAd", ActionRuns::BluFox},
	{QuickAction::PauseAlerts, "pause", "pause", "Action.PauseAlerts", ActionRuns::BluFox},
	{QuickAction::Brb, "brb", "clock", "Action.Brb", ActionRuns::Obs},
	{QuickAction::ReplayAlert, "replay", "repeat", "Action.ReplayAlert", ActionRuns::BluFox},
	{QuickAction::ShoutOut, "shoutout", "megaphone", "Action.ShoutOut", ActionRuns::BluFox},
	{QuickAction::StartPoll, "poll", "vote", "Action.StartPoll", ActionRuns::BluFox},
	{QuickAction::Giveaway, "giveaway", "gift", "Action.Giveaway", ActionRuns::BluFox},
	{QuickAction::ShieldMode, "shield", "shield", "Action.ShieldMode", ActionRuns::BluFox},
	{QuickAction::MuteMic, "mute", "volx", "Action.MuteMic", ActionRuns::Obs},
	{QuickAction::SaveReplay, "savereplay", "rec", "Action.SaveReplay", ActionRuns::Obs},
	{QuickAction::EmoteOnly, "emoteonly", "chat", "Action.EmoteOnly", ActionRuns::BluFox},
	{QuickAction::Prediction, "prediction", "trophy", "Action.Prediction", ActionRuns::BluFox},
	{QuickAction::SkipSong, "skipsong", "music", "Action.SkipSong", ActionRuns::BluFox},
	{QuickAction::HideChatOverlay, "hidechat", "eyeoff", "Action.HideChatOverlay", ActionRuns::Obs},
	{QuickAction::TestAlert, "testalert", "zap", "Action.TestAlert", ActionRuns::BluFox},
	{QuickAction::Raid, "raid", "users", "Action.Raid", ActionRuns::BluFox},
	{QuickAction::StartRecording, "record", "film", "Action.StartRecording", ActionRuns::Obs},
	{QuickAction::GoalPlusOne, "goal", "target", "Action.GoalPlusOne", ActionRuns::BluFox},
}};

constexpr int kAdLengths[] = {30, 60, 90, 120, 150, 180};

std::vector<std::string_view> split(std::string_view s, char sep)
{
	std::vector<std::string_view> out;
	size_t start = 0;
	while (start <= s.size()) {
		const size_t at = s.find(sep, start);
		if (at == std::string_view::npos) {
			out.push_back(s.substr(start));
			break;
		}
		out.push_back(s.substr(start, at - start));
		start = at + 1;
	}
	return out;
}

// Scene names can hold any character: the separators are written as %xx.
std::string escape(std::string_view s)
{
	static const char *hex = "0123456789ABCDEF";
	std::string out;
	for (const char ch : s) {
		const auto c = static_cast<unsigned char>(ch);
		if (c == '%' || c == ',' || c == '|' || c == '=' || c == ';' || c < 0x20) {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		} else {
			out += ch;
		}
	}
	return out;
}

int hexValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

std::string unescape(std::string_view s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '%' && i + 2 < s.size()) {
			const int hi = hexValue(s[i + 1]);
			const int lo = hexValue(s[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out += static_cast<char>(hi * 16 + lo);
				i += 2;
				continue;
			}
		}
		out += s[i];
	}
	return out;
}

int toInt(std::string_view s, int fallback)
{
	if (s.empty() || s.size() > 9)
		return fallback;
	int v = 0;
	for (const char c : s) {
		if (c < '0' || c > '9')
			return fallback;
		v = v * 10 + (c - '0');
	}
	return v;
}

bool isSpace(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::string_view trim(std::string_view s)
{
	while (!s.empty() && isSpace(s.front()))
		s.remove_prefix(1);
	while (!s.empty() && isSpace(s.back()))
		s.remove_suffix(1);
	return s;
}

std::string lower(std::string_view s)
{
	std::string out(s);
	for (char &c : out)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	return out;
}

std::string joinEscaped(const std::vector<std::string> &items)
{
	std::string out;
	for (size_t i = 0; i < items.size(); ++i) {
		if (i)
			out += ';';
		out += escape(items[i]);
	}
	return out;
}

std::vector<std::string> splitEscaped(std::string_view s, int maxItems, int maxLength)
{
	std::vector<std::string> out;
	if (s.empty())
		return out;
	for (const std::string_view part : split(s, ';')) {
		const std::string item = cutText(unescape(part), maxLength);
		if (!item.empty() && int(out.size()) < maxItems)
			out.push_back(item);
	}
	return out;
}

} // namespace

int clampPollSeconds(int seconds)
{
	return std::clamp(seconds, 15, 1800);
}

int clampPredictionSeconds(int seconds)
{
	return std::clamp(seconds, 30, 1800);
}

int clampGiveawayMinutes(int minutes)
{
	return minutes <= 0 ? 0 : (std::min)(minutes, 120); // (): windows.h min macro
}

int clampGiveawayWinners(int winners)
{
	return std::clamp(winners, 1, 10);
}

std::string cutText(std::string_view text, int max)
{
	const std::string_view t = trim(text);
	std::string out;
	int count = 0;
	for (size_t i = 0; i < t.size();) {
		const auto c = static_cast<unsigned char>(t[i]);
		size_t len = 1;
		if (c >= 0xF0)
			len = 4;
		else if (c >= 0xE0)
			len = 3;
		else if (c >= 0xC0)
			len = 2;
		if (i + len > t.size() || count >= max)
			break;
		out.append(t.substr(i, len));
		i += len;
		++count;
	}
	return std::string(trim(out));
}

std::vector<std::string> splitChoices(std::string_view text, int maxItems, int maxLength)
{
	std::vector<std::string> out;
	std::vector<std::string> seen;
	for (const std::string_view part : split(text, ',')) {
		const std::string item = cutText(part, maxLength);
		if (item.empty())
			continue;
		const std::string key = lower(item);
		if (std::find(seen.begin(), seen.end(), key) != seen.end())
			continue;
		if (int(out.size()) >= maxItems)
			break;
		seen.push_back(key);
		out.push_back(item);
	}
	return out;
}

std::string joinChoices(const std::vector<std::string> &choices)
{
	std::string out;
	for (size_t i = 0; i < choices.size(); ++i) {
		if (i)
			out += ", ";
		out += choices[i];
	}
	return out;
}

bool pollReady(const PollSettings &s)
{
	return !s.title.empty() && s.choices.size() >= 2;
}

bool predictionReady(const PredictionSettings &s)
{
	return !s.title.empty() && s.outcomes.size() >= 2;
}

bool giveawayReady(const GiveawaySettings &s)
{
	return !s.prize.empty() && !s.keyword.empty();
}

std::string cleanTwitchLogin(std::string_view text)
{
	std::string_view t = trim(text);
	if (!t.empty() && t.front() == '@')
		t.remove_prefix(1);
	if (t.empty() || t.size() > 25)
		return std::string();
	for (const char c : t)
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
			return std::string();
	return lower(t);
}

const char *giveawayWhoId(GiveawayWho who)
{
	switch (who) {
	case GiveawayWho::Followers:
		return "followers";
	case GiveawayWho::Subs:
		return "subs";
	case GiveawayWho::Everyone:
		break;
	}
	return "everyone";
}

GiveawayWho parseGiveawayWho(std::string_view id)
{
	if (id == "followers")
		return GiveawayWho::Followers;
	if (id == "subs")
		return GiveawayWho::Subs;
	return GiveawayWho::Everyone;
}

const std::array<QuickActionInfo, kQuickActionCount> &quickActionCatalog()
{
	return kCatalog;
}

const QuickActionInfo &quickActionInfo(QuickAction a)
{
	for (const QuickActionInfo &info : kCatalog)
		if (info.id == a)
			return info;
	return kCatalog[0];
}

std::optional<QuickAction> quickActionFromKey(std::string_view key)
{
	for (const QuickActionInfo &info : kCatalog)
		if (key == info.key)
			return info.id;
	return std::nullopt;
}

QuickActionLayout defaultQuickActions()
{
	QuickActionLayout l;
	l.chosen = {QuickAction::Marker,      QuickAction::Clip, QuickAction::RunAd,
		    QuickAction::PauseAlerts, QuickAction::Brb,  QuickAction::ReplayAlert};
	return l;
}

bool hasQuickAction(const QuickActionLayout &layout, QuickAction a)
{
	return std::find(layout.chosen.begin(), layout.chosen.end(), a) != layout.chosen.end();
}

bool addQuickAction(QuickActionLayout &layout, QuickAction a)
{
	if (hasQuickAction(layout, a) || int(layout.chosen.size()) >= kMaxQuickActions)
		return false;
	layout.chosen.push_back(a);
	return true;
}

bool removeQuickAction(QuickActionLayout &layout, QuickAction a)
{
	const auto it = std::find(layout.chosen.begin(), layout.chosen.end(), a);
	if (it == layout.chosen.end())
		return false;
	layout.chosen.erase(it);
	return true;
}

bool moveQuickAction(QuickActionLayout &layout, int from, int to)
{
	const int n = int(layout.chosen.size());
	if (from < 0 || from >= n || to < 0 || to >= n || from == to)
		return false;
	const QuickAction a = layout.chosen[size_t(from)];
	layout.chosen.erase(layout.chosen.begin() + from);
	layout.chosen.insert(layout.chosen.begin() + to, a);
	return true;
}

std::vector<QuickAction> moreQuickActions(const QuickActionLayout &layout)
{
	std::vector<QuickAction> out;
	for (const QuickActionInfo &info : kCatalog)
		if (!hasQuickAction(layout, info.id))
			out.push_back(info.id);
	return out;
}

int clampAdLength(int seconds)
{
	int best = kAdLengths[0];
	for (const int l : kAdLengths)
		if (std::abs(l - seconds) < std::abs(best - seconds))
			best = l;
	return best;
}

std::string serializeQuickActions(const QuickActionLayout &layout)
{
	std::string out;
	for (size_t i = 0; i < layout.chosen.size(); ++i) {
		if (i)
			out += ',';
		out += quickActionInfo(layout.chosen[i]).key;
	}
	out += "|cols=" + std::to_string(layout.columns);
	out += "|ad=" + std::to_string(layout.ad.lengthSeconds) + ',' + escape(layout.ad.beforeScene) + ',' +
	       (layout.ad.backAfter ? "1" : "0");
	out += std::string("|clip=") + (layout.clip.alsoMarker ? "1" : "0");
	out += "|brb=" + escape(layout.brbScene);
	out += "|poll=" + std::to_string(layout.poll.seconds) + ',' + escape(layout.poll.title) + ',' +
	       joinEscaped(layout.poll.choices);
	out += "|pred=" + std::to_string(layout.prediction.seconds) + ',' + escape(layout.prediction.title) + ',' +
	       joinEscaped(layout.prediction.outcomes);
	const GiveawaySettings &g = layout.giveaway;
	out += "|give=" + std::to_string(g.minutes) + ',' + std::to_string(g.winners) + ',' + giveawayWhoId(g.who) +
	       ',' + escape(g.keyword) + ',' + escape(g.prize);
	out += "|goal=" + escape(layout.goalOverlay);
	out += "|raid=" + layout.raidLogin;
	return out;
}

QuickActionLayout parseQuickActions(std::string_view text)
{
	QuickActionLayout out = defaultQuickActions();
	if (text.empty())
		return out;
	const auto parts = split(text, '|');
	out.chosen.clear();
	for (const std::string_view key : split(parts[0], ',')) {
		const auto a = quickActionFromKey(key);
		if (a && !hasQuickAction(out, *a) && int(out.chosen.size()) < kMaxQuickActions)
			out.chosen.push_back(*a);
	}
	for (size_t i = 1; i < parts.size(); ++i) {
		const std::string_view p = parts[i];
		const size_t eq = p.find('=');
		if (eq == std::string_view::npos)
			continue;
		const std::string_view k = p.substr(0, eq);
		const std::string_view v = p.substr(eq + 1);
		if (k == "cols") {
			const int c = toInt(v, 3);
			out.columns = c >= 2 && c <= 4 ? c : 3;
		} else if (k == "ad") {
			const auto f = split(v, ',');
			out.ad.lengthSeconds = clampAdLength(toInt(f[0], 180));
			out.ad.beforeScene = f.size() > 1 ? unescape(f[1]) : std::string();
			out.ad.backAfter = f.size() > 2 ? f[2] != "0" : true;
		} else if (k == "clip") {
			out.clip.alsoMarker = v == "1";
		} else if (k == "brb") {
			out.brbScene = unescape(v);
		} else if (k == "poll") {
			const auto f = split(v, ',');
			out.poll.seconds = clampPollSeconds(toInt(f[0], 120));
			out.poll.title = f.size() > 1 ? cutText(unescape(f[1]), kPollTitleMax) : std::string();
			out.poll.choices = f.size() > 2 ? splitEscaped(f[2], kPollChoicesMax, kChoiceMax)
							: std::vector<std::string>();
		} else if (k == "pred") {
			const auto f = split(v, ',');
			out.prediction.seconds = clampPredictionSeconds(toInt(f[0], 120));
			out.prediction.title = f.size() > 1 ? cutText(unescape(f[1]), kPredictionTitleMax)
							    : std::string();
			out.prediction.outcomes = f.size() > 2 ? splitEscaped(f[2], kPredictionOutcomesMax, kChoiceMax)
							       : std::vector<std::string>();
		} else if (k == "give") {
			const auto f = split(v, ',');
			GiveawaySettings &g = out.giveaway;
			g.minutes = clampGiveawayMinutes(toInt(f[0], 0));
			g.winners = f.size() > 1 ? clampGiveawayWinners(toInt(f[1], 1)) : 1;
			g.who = f.size() > 2 ? parseGiveawayWho(f[2]) : GiveawayWho::Everyone;
			g.keyword = f.size() > 3 ? cutText(unescape(f[3]), kGiveawayKeywordMax) : std::string();
			g.prize = f.size() > 4 ? cutText(unescape(f[4]), kGiveawayPrizeMax) : std::string();
		} else if (k == "goal") {
			const std::string id = unescape(v);
			bool ok = id.size() <= 40;
			for (const char c : id)
				ok = ok && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
					    (c >= '0' && c <= '9') || c == '-' || c == '_');
			out.goalOverlay = ok ? id : std::string();
		} else if (k == "raid") {
			out.raidLogin = cleanTwitchLogin(v);
		}
	}
	return out;
}

} // namespace blufox
