// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "chat_feed.hpp"

using namespace blufox;

static ChatLine line(const char *id, long long at, ChatPlatform p = ChatPlatform::Twitch)
{
	ChatLine l;
	l.id = id;
	l.at = at;
	l.platform = p;
	l.name = "Name";
	l.text = "text";
	return l;
}

static std::string order(const ChatFeed &feed)
{
	std::string out;
	for (const ChatLine &l : feed.lines()) {
		if (!out.empty())
			out += ',';
		out += (l.platform == ChatPlatform::Twitch ? "t:" : "y:") + l.id;
	}
	return out;
}

int main()
{
	// Merged by time, whatever order the pages come in
	ChatFeed feed;
	CHECK(feed.apply({line("1", 10), line("a", 20, ChatPlatform::YouTube), line("2", 30)}, {}));
	CHECK_EQ(order(feed), std::string("t:1,y:a,t:2"));
	CHECK(feed.apply({line("3", 25)}, {}));
	CHECK_EQ(order(feed), std::string("t:1,y:a,t:3,t:2"));

	// Lines at the cursor come again: never twice. The same id on the other
	// platform is another message.
	CHECK(!feed.apply({line("2", 30), line("3", 25)}, {}));
	CHECK(feed.apply({line("1", 40, ChatPlatform::YouTube)}, {}));
	CHECK_EQ(feed.lines().size(), 5u);

	// A moderator deleted a line: it keeps its place, marked deleted, with
	// its name and text gone; on its platform only
	CHECK(feed.apply({}, {{ChatPlatform::Twitch, "1"}}));
	CHECK_EQ(order(feed), std::string("t:1,y:a,t:3,t:2,y:1"));
	CHECK(feed.lines().front().deleted);
	CHECK(feed.lines().front().text.empty() && feed.lines().front().name.empty());
	CHECK(!feed.lines().back().deleted);                   // y:1 has the same id on YouTube
	CHECK(!feed.apply({}, {{ChatPlatform::Twitch, "1"}})); // already marked
	CHECK(!feed.apply({}, {{ChatPlatform::YouTube, "missing"}}));
	// ... and a line removed in the same page is never added
	CHECK(!feed.apply({line("9", 50)}, {{ChatPlatform::Twitch, "9"}}));
	CHECK_EQ(feed.lines().size(), 5u);
	CHECK(!feed.apply({line("", 60)}, {}));

	// At most kChatMaxLines, the oldest go
	ChatFeed big;
	std::vector<ChatLine> many;
	for (int i = 0; i < static_cast<int>(kChatMaxLines) + 30; ++i)
		many.push_back(line(std::to_string(i).c_str(), i));
	CHECK(big.apply(many, {}));
	CHECK_EQ(big.lines().size(), kChatMaxLines);
	CHECK_EQ(big.lines().front().id, std::string("30"));
	big.clear();
	CHECK(big.lines().empty());

	// Parsing helpers
	ChatPlatform p = ChatPlatform::Twitch;
	CHECK(parseChatPlatform("youtube", p) && p == ChatPlatform::YouTube);
	CHECK(parseChatPlatform("twitch", p) && p == ChatPlatform::Twitch);
	CHECK(!parseChatPlatform("kick", p));
	CHECK(!parseChatPlatform("Twitch", p));
	CHECK(isHexColor("#1E90ff"));
	CHECK(!isHexColor("red"));
	CHECK(!isHexColor("#12345"));
	CHECK(!isHexColor("#12345g"));
	CHECK(!isHexColor("1234567"));
	CHECK(isValidChatCursor("1797300000000"));
	CHECK(isValidChatCursor("0"));
	CHECK(!isValidChatCursor(""));
	CHECK(!isValidChatCursor("-1"));
	CHECK(!isValidChatCursor("12a"));
	CHECK(!isValidChatCursor("1234567890123456"));

	// UTF-8 is never cut in the middle of a character
	CHECK_EQ(cutUtf8("abc", 10), std::string("abc"));
	CHECK_EQ(cutUtf8("abcdef", 3), std::string("abc"));
	CHECK_EQ(cutUtf8("a\xC3\xA4", 2), std::string("a"));        // "aä"
	CHECK_EQ(cutUtf8("\xF0\x9F\xA6\x8A!", 3), std::string("")); // fox emoji
	CHECK_EQ(cutUtf8("\xF0\x9F\xA6\x8A!", 4), std::string("\xF0\x9F\xA6\x8A"));

	// Polling: the server's hint, kept in bounds, slower after failures
	CHECK_EQ(chatPollDelayMs(3000, 0), 3000);
	CHECK_EQ(chatPollDelayMs(500, 0), 2000);
	CHECK_EQ(chatPollDelayMs(999999, 0), 60000);
	CHECK_EQ(chatPollDelayMs(0, 0), 15000);
	CHECK_EQ(chatPollDelayMs(3000, 2), 12000);
	CHECK_EQ(chatPollDelayMs(3000, 50), 60000);

	TEST_MAIN_END();
}
