// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's read-only chat (Twitch + YouTube from BluFox, docs/API.md
// "GET chat"). Pure C++17, unit tested.
//
// DOCK ONLY: these lines are shown in the BluFox Live dock and nowhere else.
// They must never be turned into an OBS source or added to a scene or an
// output: Twitch's Terms of Service forbid showing merged chat of other
// platforms on the Twitch stream. The plugin registers no source for them.
#pragma once

#include <cstddef>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace blufox {

enum class ChatPlatform { Twitch, YouTube };

struct ChatLine {
	std::string id; // the platform's message id (unique per platform)
	ChatPlatform platform = ChatPlatform::Twitch;
	long long at = 0; // ms since 1970, when BluFox saw it
	std::string name;
	std::string color; // "#rrggbb" or empty
	std::string text;
	bool bot = false; // posted by BluFox's own bot
	// A moderator deleted it: the list keeps its place and says so, with the
	// name and the text gone.
	bool deleted = false;
};

struct ChatRemoval {
	ChatPlatform platform = ChatPlatform::Twitch;
	std::string id;
};

constexpr size_t kChatMaxLines = 200;
constexpr size_t kChatMaxIdBytes = 200;
constexpr size_t kChatMaxNameBytes = 200;
constexpr size_t kChatMaxTextBytes = 2400;

// The lines the dock shows, oldest first, at most kChatMaxLines.
class ChatFeed {
public:
	// Adds new lines (ids already shown are skipped), marks removed lines as
	// deleted (their name and text are dropped) and keeps the newest
	// kChatMaxLines. True when anything changed.
	bool apply(const std::vector<ChatLine> &lines, const std::vector<ChatRemoval> &removed);
	void clear() { lines_.clear(); }
	const std::deque<ChatLine> &lines() const { return lines_; }

private:
	bool contains(ChatPlatform p, const std::string &id) const;
	std::deque<ChatLine> lines_;
};

// "twitch" / "youtube"; false for anything else.
bool parseChatPlatform(std::string_view s, ChatPlatform &out);

// "#rrggbb" only.
bool isHexColor(std::string_view s);

// A server cursor is digits only (a time in ms), at most 15 of them.
bool isValidChatCursor(std::string_view s);

// Cuts a UTF-8 string to at most maxBytes without splitting a character.
std::string cutUtf8(std::string_view s, size_t maxBytes);

// When to poll next: the server's hint, kept between 2 s and 60 s, and
// slower after failures (doubling, at most 60 s).
int chatPollDelayMs(int serverHintMs, int failures);

} // namespace blufox
