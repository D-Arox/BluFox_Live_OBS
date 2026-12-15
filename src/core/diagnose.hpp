// SPDX-License-Identifier: GPL-2.0-or-later
// Turns OBS's frame counters into one plain-language cause per output:
// network (frames dropped on the way to the platform), encoder (frames
// skipped because the encoder is too slow) or render (OBS itself can't keep
// up). The dock shows the cause and what to do about it.
#pragma once

#include <cstdint>

namespace blufox {

enum class DropCause { None, Network, Encoder, Render };

struct FrameCounters {
	int64_t networkDropped = 0; // obs_output_get_frames_dropped
	int64_t networkTotal = 0;   // obs_output_get_total_frames
	int64_t encoderSkipped = 0; // video_output_get_skipped_frames
	int64_t encoderTotal = 0;   // video_output_get_total_frames
	int64_t renderLagged = 0;   // obs_get_lagged_frames
	int64_t renderTotal = 0;    // obs_get_total_frames
};

struct DropDiagnosis {
	DropCause cause = DropCause::None;
	double percent = 0.0; // share of frames affected by that cause
};

// A cause counts from 1 % of frames (and at least 30 frames). With several
// causes, the one earliest in the chain wins (render, then encoder, then
// network), because fixing it often fixes the others.
DropDiagnosis diagnoseDrops(const FrameCounters &now, const FrameCounters &before);

} // namespace blufox
