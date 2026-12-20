// SPDX-License-Identifier: GPL-2.0-or-later
// The BluFox server upload test's sender: random test data to BluFox's
// server (POST /speedtest/<id>/chunk, see docs/API.md), paced like a stream
// (core/speedtest.hpp SpeedPacer), a few requests in flight at once, on its
// own thread with libcurl. Only to a BluFox host (the same allowlist and
// token rule as every BluFox request); https only, no redirects.
#pragma once

#include "../core/speedtest.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace blufox {

class UploadProbe {
public:
	struct Stats {
		unsigned long long sentBytes = 0;
		int droppedFrames = 0;
		int totalFrames = 0;
		double congestion = 0.0;
		// The server refused a chunk or the connection failed: the test is
		// over (status: the HTTP status, 0 for no answer).
		bool failed = false;
		int failStatus = 0;
		bool started = false; // at least one chunk got through
	};

	// 'chunkUrl' ends with "?step=" (the step number is added per request).
	// False from start() when the URL isn't a BluFox https URL.
	UploadProbe(std::string chunkUrl, std::string token, long long serverMaxChunkBytes);
	~UploadProbe(); // stops, joins, wipes the token

	bool start(int kbps);
	// The next step: its rate, and its number for the requests from now on.
	void setStep(int kbps, int step);
	Stats stats();
	void stop();

private:
	void run();

	std::string chunkUrl_;
	std::string token_;
	long long maxChunk_ = 0;
	std::thread thread_;
	std::atomic<bool> stopping_{false};
	std::mutex mutex_; // guards everything below
	SpeedPacer pacer_;
	int step_ = 0;
	Stats stats_;
};

} // namespace blufox
