// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "diagnose.hpp"

using namespace blufox;

static FrameCounters counters(int64_t netD, int64_t netT, int64_t encS, int64_t encT, int64_t renL, int64_t renT)
{
	FrameCounters c;
	c.networkDropped = netD;
	c.networkTotal = netT;
	c.encoderSkipped = encS;
	c.encoderTotal = encT;
	c.renderLagged = renL;
	c.renderTotal = renT;
	return c;
}

int main()
{
	const FrameCounters zero;

	// Healthy
	CHECK(diagnoseDrops(counters(5, 10000, 2, 10000, 1, 10000), zero).cause == DropCause::None);

	// Network only
	{
		auto d = diagnoseDrops(counters(500, 10000, 0, 10000, 0, 10000), zero);
		CHECK(d.cause == DropCause::Network);
		CHECK(d.percent > 4.9 && d.percent < 5.1);
	}
	// Encoder beats network
	CHECK(diagnoseDrops(counters(500, 10000, 300, 10000, 0, 10000), zero).cause == DropCause::Encoder);
	// Render beats everything
	CHECK(diagnoseDrops(counters(500, 10000, 300, 10000, 200, 10000), zero).cause == DropCause::Render);
	// Too few frames to say anything
	CHECK(diagnoseDrops(counters(20, 100, 0, 100, 0, 100), zero).cause == DropCause::None);

	// Only the window since 'before' counts: old drops are forgiven
	{
		const FrameCounters before = counters(500, 10000, 0, 10000, 0, 10000);
		const FrameCounters now = counters(505, 20000, 0, 20000, 0, 20000);
		CHECK(diagnoseDrops(now, before).cause == DropCause::None);
	}
	// A restarted output (counters went down) is read from zero
	CHECK(diagnoseDrops(counters(100, 2000, 0, 2000, 0, 2000), counters(900, 90000, 0, 90000, 0, 90000)).cause ==
	      DropCause::Network);

	TEST_MAIN_END();
}
