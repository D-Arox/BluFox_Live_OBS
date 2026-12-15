// SPDX-License-Identifier: GPL-2.0-or-later
#include "diagnose.hpp"

namespace blufox {

namespace {

bool significant(int64_t bad, int64_t total, double &percent)
{
	if (bad < 30 || total <= 0)
		return false;
	percent = static_cast<double>(bad) * 100.0 / static_cast<double>(total);
	return percent >= 1.0;
}

int64_t delta(int64_t now, int64_t before)
{
	return now >= before ? now - before : now; // counters reset when an output restarts
}

} // namespace

DropDiagnosis diagnoseDrops(const FrameCounters &now, const FrameCounters &before)
{
	DropDiagnosis d;
	double p = 0.0;
	if (significant(delta(now.renderLagged, before.renderLagged), delta(now.renderTotal, before.renderTotal), p)) {
		d.cause = DropCause::Render;
		d.percent = p;
		return d;
	}
	if (significant(delta(now.encoderSkipped, before.encoderSkipped), delta(now.encoderTotal, before.encoderTotal),
			p)) {
		d.cause = DropCause::Encoder;
		d.percent = p;
		return d;
	}
	if (significant(delta(now.networkDropped, before.networkDropped), delta(now.networkTotal, before.networkTotal),
			p)) {
		d.cause = DropCause::Network;
		d.percent = p;
		return d;
	}
	return d;
}

} // namespace blufox
