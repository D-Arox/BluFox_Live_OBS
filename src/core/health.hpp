// SPDX-License-Identifier: GPL-2.0-or-later
// The dock's health strip: what each output really sends (from OBS's byte
// counter), frames it dropped, and the PC's CPU, each with a colour. Pure
// C++17, unit tested.
#pragma once

#include <cstdint>
#include <deque>
#include <string>

namespace blufox {

// What an output sends, measured from obs_output_get_total_bytes over the
// last few seconds. A counter that goes back (the output restarted) starts over.
class BitrateMeter {
public:
	explicit BitrateMeter(int64_t windowMs = 5000) : window_(windowMs) {}
	void add(uint64_t totalBytes, int64_t nowMs);
	void reset() { samples_.clear(); }
	// -1 until there are two samples at least a second apart.
	int kbps() const;

private:
	struct Sample {
		uint64_t bytes;
		int64_t ms;
	};
	int64_t window_;
	std::deque<Sample> samples_;
};

enum class HealthTone { Ok, Warn, Bad };

struct OutputHealthInput {
	int kbps = -1;           // measured, -1 unknown
	int wantedKbps = 0;      // its configured video bitrate
	int droppedRecent = 0;   // frames dropped in the last minute or two
	int totalRecent = 0;     // frames sent in that time
	float congestion = 0.0f; // OBS's congestion (0..1)
	bool reconnecting = false;
};

// Green while it sends what it should; amber the moment frames drop or it
// sends far less than wanted; red while reconnecting or losing 5 % or more.
HealthTone outputHealth(const OutputHealthInput &in);
HealthTone cpuHealth(double percent);

// "6.0 Mb/s" (from 1000 kb/s) or "850 kb/s".
std::string formatBitrate(int kbps);

} // namespace blufox
