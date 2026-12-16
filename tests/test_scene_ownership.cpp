// SPDX-License-Identifier: GPL-2.0-or-later
// Which scene items the builder may change again, and unique names.
#include "check.hpp"

#include "scene_ownership.hpp"

#include <clocale>
#include <string>
#include <vector>

using namespace blufox;

namespace {

ItemTransform placed()
{
	ItemTransform t;
	t.posX = 1402.0f;
	t.posY = 751.625f;
	t.scaleX = 1.0f;
	t.scaleY = 1.0f;
	t.alignment = 5;
	t.boundsType = 2; // scale to inner bounds
	t.boundsAlignment = 0;
	t.boundsX = 470.0f;
	t.boundsY = 264.375f;
	t.cropTop = 360;
	return t;
}

void testRoundTrip()
{
	const ItemTransform t = placed();
	const std::string text = encodeTransform(t);
	CHECK(text.rfind("v1;", 0) == 0);
	const auto back = decodeTransform(text);
	CHECK(back.has_value());
	if (back) {
		CHECK(sameTransform(*back, t));
		CHECK_EQ(back->cropTop, 360);
		CHECK_EQ(back->boundsType, 2);
	}
	// negative numbers and rotation survive
	ItemTransform r = t;
	r.posX = -12.5f;
	r.rot = 90.0f;
	r.cropLeft = -0; // stays 0
	const auto rb = decodeTransform(encodeTransform(r));
	CHECK(rb && sameTransform(*rb, r) && rb->posX < -12.0f);
}

void testLocaleIndependent()
{
	// A German system locale (comma decimal point) must not change the record.
	const std::string before = encodeTransform(placed());
	if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") || std::setlocale(LC_NUMERIC, "de_DE")) {
		CHECK(encodeTransform(placed()) == before);
		CHECK(decodeTransform(before).has_value());
		std::setlocale(LC_NUMERIC, "C");
	}
	CHECK(before.find(',') == std::string::npos);
}

void testDamagedRecords()
{
	CHECK(!decodeTransform(""));
	CHECK(!decodeTransform("v2;1;2;3;4;5;5;0;0;0;0;0;0;0;0"));
	CHECK(!decodeTransform("v1;1;2;3;4;5;5;0;0;0;0;0;0;0"));     // a field short
	CHECK(!decodeTransform("v1;1;2;3;4;5;5;0;0;0;0;0;0;0;0;9")); // one too many
	CHECK(!decodeTransform("v1;1.5;2;3;4;5;5;0;0;0;0;0;0;0;0")); // not an integer
	CHECK(!decodeTransform("v1; 1;2;3;4;5;5;0;0;0;0;0;0;0;0"));  // space
	CHECK(!decodeTransform("v1;+1;2;3;4;5;5;0;0;0;0;0;0;0;0"));  // sign
	CHECK(!decodeTransform("v1;1;2;3;4;5;5;99;0;0;0;0;0;0;0"));  // no such bounds type
	CHECK(!decodeTransform("v1;99999999999999999999;2;3;4;5;5;0;0;0;0;0;0;0;0"));
	CHECK(decodeTransform("v1;1;2;3;4;5;5;0;0;0;0;0;0;0;0").has_value());
}

void testSameTransform()
{
	const ItemTransform a = placed();
	ItemTransform b = a;
	// what float storage and OBS's own rounding do: still the same
	b.posX += 0.2f;
	b.boundsY -= 0.3f;
	b.scaleX += 0.0004f;
	CHECK(sameTransform(a, b));
	// a nudge by one pixel is a move
	b = a;
	b.posX += 1.0f;
	CHECK(!sameTransform(a, b));
	b = a;
	b.boundsX = 520.0f; // resized
	CHECK(!sameTransform(a, b));
	b = a;
	b.cropTop = 300; // re-cropped
	CHECK(!sameTransform(a, b));
	b = a;
	b.rot = 3.0f;
	CHECK(!sameTransform(a, b));
	b = a;
	b.boundsType = 0; // bounds switched off ("Reset transform")
	CHECK(!sameTransform(a, b));
	// without bounds, the bounds numbers don't matter
	ItemTransform c = a;
	c.boundsType = 0;
	ItemTransform d = c;
	d.boundsX = 1.0f;
	d.boundsAlignment = 7;
	CHECK(sameTransform(c, d));
}

void testDecide()
{
	ItemState s;
	// never made, not there: create
	CHECK(decideItem(s) == ItemAction::Create);
	// made before, gone now: the streamer removed it
	s.madeBefore = true;
	CHECK(decideItem(s) == ItemAction::KeepRemoved);
	// there, record matches: the builder may update it
	s.exists = true;
	s.recorded = placed();
	s.current = placed();
	CHECK(decideItem(s) == ItemAction::Update);
	// moved in OBS: kept
	s.current.posY -= 40.0f;
	CHECK(decideItem(s) == ItemAction::KeepMoved);
	// resized in OBS: kept
	s.current = placed();
	s.current.scaleX = 1.2f;
	CHECK(decideItem(s) == ItemAction::KeepMoved);
	// there but no record (the streamer's own source with the same name, or a
	// damaged record): never touched
	s.recorded.reset();
	s.current = placed();
	CHECK(decideItem(s) == ItemAction::NotOurs);
	s.madeBefore = false;
	CHECK(decideItem(s) == ItemAction::NotOurs);
}

void testNames()
{
	CHECK(sameName("BluFox Live", "blufox live"));
	CHECK(!sameName("BluFox Live", "BluFox Live 2"));
	CHECK(uniqueName("BluFox Live", {}) == "BluFox Live");
	CHECK(uniqueName("BluFox Live", {"Untitled", "Demo"}) == "BluFox Live");
	CHECK(uniqueName("BluFox Live", {"BluFox Live"}) == "BluFox Live 2");
	CHECK(uniqueName("BluFox Live", {"blufox live", "BluFox Live 2"}) == "BluFox Live 3");
	CHECK(uniqueName("BluFox Live", {"BluFox Live 2"}) == "BluFox Live");
	CHECK(uniqueName("Gameplay", {"Gameplay", "Gameplay 3"}) == "Gameplay 2");
	// non-ASCII names compare exactly (no folding beyond ASCII)
	CHECK(uniqueName("Spiel", {"SPIEL"}) == "Spiel 2");
	CHECK(uniqueName("\xC3\x9C"
			 "bertragung",
			 {"\xC3\xBC"
			  "bertragung"}) == "\xC3\x9C"
					    "bertragung"); // "Übertragung", "übertragung"
}

void testKeys()
{
	CHECK(joinKeys({"camera", "overlay:chat"}) == "camera|overlay:chat");
	CHECK(joinKeys({"a|b", "", "c"}) == "c");
	const auto keys = splitKeys("camera|overlay:chat||camera");
	CHECK_EQ(keys.size(), size_t(2));
	CHECK(splitKeys("").empty());
	CHECK(splitKeys(std::string(80, 'x')).empty());
}

} // namespace

int main()
{
	testRoundTrip();
	testLocaleIndependent();
	testDamagedRecords();
	testSameTransform();
	testDecide();
	testNames();
	testKeys();
	TEST_MAIN_END();
}
