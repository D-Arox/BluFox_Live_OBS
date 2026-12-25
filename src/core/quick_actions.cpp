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
		if (c == '%' || c == ',' || c == '|' || c == '=' || c < 0x20) {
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

} // namespace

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
		}
	}
	return out;
}

} // namespace blufox
