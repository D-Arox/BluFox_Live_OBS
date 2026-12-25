// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.hpp"
#include "health.hpp"

#include <string>

using namespace blufox;

int main()
{
	BitrateMeter m(5000);
	CHECK_EQ(m.kbps(), -1);
	m.add(0, 0);
	CHECK_EQ(m.kbps(), -1);
	m.add(375000, 500); // too short to say
	CHECK_EQ(m.kbps(), -1);
	m.add(750000, 1000); // 750 kB in 1 s = 6000 kb/s
	CHECK_EQ(m.kbps(), 6000);
	for (int s = 2; s <= 20; ++s)
		m.add(uint64_t(s) * 750000, s * 1000);
	CHECK_EQ(m.kbps(), 6000);
	// The output restarted: its counter starts over.
	m.add(1000, 21000);
	CHECK_EQ(m.kbps(), -1);
	m.reset();
	CHECK_EQ(m.kbps(), -1);

	OutputHealthInput in;
	in.kbps = 6000;
	in.wantedKbps = 6000;
	CHECK(outputHealth(in) == HealthTone::Ok);
	in.droppedRecent = 12;
	in.totalRecent = 3600;
	CHECK(outputHealth(in) == HealthTone::Warn);
	in.droppedRecent = 400;
	CHECK(outputHealth(in) == HealthTone::Bad);
	in.droppedRecent = 0;
	in.kbps = 2000; // far below what it should send
	CHECK(outputHealth(in) == HealthTone::Warn);
	in.kbps = 6000;
	in.congestion = 0.5f;
	CHECK(outputHealth(in) == HealthTone::Warn);
	in.congestion = 0.0f;
	in.reconnecting = true;
	CHECK(outputHealth(in) == HealthTone::Bad);

	CHECK(cpuHealth(38.0) == HealthTone::Ok);
	CHECK(cpuHealth(80.0) == HealthTone::Warn);
	CHECK(cpuHealth(95.0) == HealthTone::Bad);

	CHECK_EQ(formatBitrate(6000), std::string("6.0 Mb/s"));
	CHECK_EQ(formatBitrate(12345), std::string("12.3 Mb/s"));
	CHECK_EQ(formatBitrate(850), std::string("850 kb/s"));
	CHECK_EQ(formatBitrate(-1), std::string());

	TEST_MAIN_END();
}
