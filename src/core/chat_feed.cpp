// SPDX-License-Identifier: GPL-2.0-or-later
#include "chat_feed.hpp"

#include <algorithm>

namespace blufox {

bool ChatFeed::contains(ChatPlatform p, const std::string &id) const
{
	return std::any_of(lines_.begin(), lines_.end(),
			   [&](const ChatLine &l) { return l.platform == p && l.id == id; });
}

bool ChatFeed::apply(const std::vector<ChatLine> &lines, const std::vector<ChatRemoval> &removed)
{
	bool changed = false;
	for (const ChatRemoval &r : removed) {
		const auto before = lines_.size();
		lines_.erase(
			std::remove_if(lines_.begin(), lines_.end(),
				       [&](const ChatLine &l) { return l.platform == r.platform && l.id == r.id; }),
			lines_.end());
		changed = changed || lines_.size() != before;
	}
	for (const ChatLine &line : lines) {
		if (line.id.empty() || contains(line.platform, line.id))
			continue;
		const bool removedAlready = std::any_of(removed.begin(), removed.end(), [&](const ChatRemoval &r) {
			return r.platform == line.platform && r.id == line.id;
		});
		if (removedAlready)
			continue;
		// Keep the order by time; a line with the same time goes after the others.
		auto pos = std::upper_bound(lines_.begin(), lines_.end(), line.at,
					    [](long long at, const ChatLine &l) { return at < l.at; });
		lines_.insert(pos, line);
		changed = true;
	}
	while (lines_.size() > kChatMaxLines) {
		lines_.pop_front();
		changed = true;
	}
	return changed;
}

bool parseChatPlatform(std::string_view s, ChatPlatform &out)
{
	if (s == "twitch") {
		out = ChatPlatform::Twitch;
		return true;
	}
	if (s == "youtube") {
		out = ChatPlatform::YouTube;
		return true;
	}
	return false;
}

bool isHexColor(std::string_view s)
{
	if (s.size() != 7 || s[0] != '#')
		return false;
	for (size_t i = 1; i < s.size(); ++i) {
		const char c = s[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
			return false;
	}
	return true;
}

bool isValidChatCursor(std::string_view s)
{
	if (s.empty() || s.size() > 15)
		return false;
	return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

std::string cutUtf8(std::string_view s, size_t maxBytes)
{
	if (s.size() <= maxBytes)
		return std::string(s);
	size_t end = maxBytes;
	// Step back over continuation bytes (10xxxxxx) to a character start.
	while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80)
		--end;
	return std::string(s.substr(0, end));
}

int chatPollDelayMs(int serverHintMs, int failures)
{
	int delay = std::clamp(serverHintMs > 0 ? serverHintMs : 15000, 2000, 60000);
	for (int i = 0; i < failures && delay < 60000; ++i)
		delay *= 2;
	return std::min(delay, 60000);
}

} // namespace blufox
