// SPDX-License-Identifier: GPL-2.0-or-later
#include "upload_probe.hpp"

#include "http_client.hpp"

#include "../core/url.hpp"
#include "../secrets/credential_store.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

namespace blufox {

namespace {

constexpr int kInFlight = 3;       // requests at once: one finishing never leaves the line idle
constexpr int kLoopMs = 5;         // how often the pacer makes data ready
constexpr size_t kReplyMax = 4096; // the server answers {"bytes":..,"ms":..}

// 4 MiB of random bytes, made once: test data that no proxy can compress.
const std::vector<unsigned char> &randomData()
{
	static const std::vector<unsigned char> data = [] {
		std::vector<unsigned char> d(4u * 1024u * 1024u);
		std::random_device seed;
		std::mt19937_64 gen((static_cast<unsigned long long>(seed()) << 32) ^ seed());
		for (size_t i = 0; i + 8 <= d.size(); i += 8) {
			const unsigned long long v = gen();
			std::memcpy(&d[i], &v, 8);
		}
		return d;
	}();
	return data;
}

struct Transfer {
	CURL *easy = nullptr;
	curl_slist *headers = nullptr;
	long long left = 0; // bytes of this request still to send
	size_t offset = 0;  // where in the random data
	bool paused = false;
	std::string reply;
	std::mutex *mutex = nullptr;
	SpeedPacer *pacer = nullptr;
};

size_t readChunk(char *buffer, size_t size, size_t nitems, void *userdata)
{
	auto *t = static_cast<Transfer *>(userdata);
	const long long room = static_cast<long long>(size * nitems);
	long long n = 0;
	{
		std::lock_guard<std::mutex> lock(*t->mutex);
		n = t->pacer->take((std::min)(room, t->left)); // (std::min): windows.h defines a min macro
	}
	if (n <= 0) {
		if (t->left <= 0)
			return 0; // done
		t->paused = true;
		return CURL_READFUNC_PAUSE; // nothing ready yet: the loop resumes it
	}
	const std::vector<unsigned char> &data = randomData();
	for (long long copied = 0; copied < n;) {
		const size_t chunk = (std::min)(static_cast<size_t>(n - copied), data.size() - t->offset);
		std::memcpy(buffer + copied, data.data() + t->offset, chunk);
		copied += static_cast<long long>(chunk);
		t->offset = (t->offset + chunk) % data.size();
	}
	t->left -= n;
	return static_cast<size_t>(n);
}

size_t keepReply(char *ptr, size_t size, size_t nmemb, void *userdata)
{
	auto *t = static_cast<Transfer *>(userdata);
	const size_t bytes = size * nmemb;
	if (t->reply.size() + bytes > kReplyMax)
		return 0;
	t->reply.append(ptr, bytes);
	return bytes;
}

long long nowMs()
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

} // namespace

UploadProbe::UploadProbe(std::string chunkUrl, std::string token, long long serverMaxChunkBytes)
	: chunkUrl_(std::move(chunkUrl)),
	  token_(std::move(token)),
	  maxChunk_(serverMaxChunkBytes)
{
}

UploadProbe::~UploadProbe()
{
	stop();
	secrets::wipe(token_);
}

bool UploadProbe::start(int kbps)
{
	// The same rules as every BluFox request: https to a BluFox host only,
	// and the token never anywhere else.
	const std::string probeUrl = chunkUrl_ + "0";
	if (!isAllowedHttpsUrl(probeUrl, blufoxAllowlist()) || !mayCarryBluFoxToken(probeUrl) || token_.empty())
		return false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		pacer_.setRate(kbps);
		pacer_.advance(nowMs());
		step_ = 0;
	}
	randomData(); // made here, not while the clock runs
	stopping_ = false;
	thread_ = std::thread([this] { run(); });
	return true;
}

void UploadProbe::setStep(int kbps, int step)
{
	std::lock_guard<std::mutex> lock(mutex_);
	pacer_.advance(nowMs());
	pacer_.setRate(kbps);
	step_ = step;
}

UploadProbe::Stats UploadProbe::stats()
{
	std::lock_guard<std::mutex> lock(mutex_);
	pacer_.advance(nowMs());
	Stats s = stats_;
	s.sentBytes = pacer_.sentBytes();
	s.droppedFrames = pacer_.droppedFrames();
	s.totalFrames = pacer_.totalFrames();
	s.congestion = pacer_.congestion();
	return s;
}

void UploadProbe::stop()
{
	stopping_ = true;
	if (thread_.joinable())
		thread_.join();
}

void UploadProbe::run()
{
	CURLM *multi = curl_multi_init();
	if (!multi) {
		std::lock_guard<std::mutex> lock(mutex_);
		stats_.failed = true;
		return;
	}
	const std::string ua = HttpClient::userAgent();
	std::string auth = "Authorization: Bearer " + token_;
	std::vector<Transfer *> active;

	auto add = [&]() -> bool {
		int step = 0;
		long long size = 0;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			step = step_;
			size = speedTestChunkBytes(pacer_.rateKbps(), maxChunk_);
		}
		const std::string url = chunkUrl_ + std::to_string(step);
		if (!isAllowedHttpsUrl(url, blufoxAllowlist()) || !mayCarryBluFoxToken(url))
			return false;
		auto *t = new Transfer();
		t->easy = curl_easy_init();
		if (!t->easy) {
			delete t;
			return false;
		}
		t->left = size;
		t->offset = static_cast<size_t>(std::rand()) % randomData().size();
		t->mutex = &mutex_;
		t->pacer = &pacer_;
		t->headers = curl_slist_append(t->headers, "Accept: application/json");
		t->headers = curl_slist_append(t->headers, "Content-Type: application/octet-stream");
		t->headers = curl_slist_append(t->headers, "Expect:"); // no 100-continue round trip
		t->headers = curl_slist_append(t->headers, auth.c_str());
		CURL *e = t->easy;
		curl_easy_setopt(e, CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
		curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, "https");
		curl_easy_setopt(e, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
		curl_easy_setopt(e, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
		curl_easy_setopt(e, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
		curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, 2L);
		curl_easy_setopt(e, CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2));
#ifdef _WIN32
		curl_easy_setopt(e, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
#endif
		curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT, 10L);
		curl_easy_setopt(e, CURLOPT_TIMEOUT, 30L);
		curl_easy_setopt(e, CURLOPT_USERAGENT, ua.c_str());
		curl_easy_setopt(e, CURLOPT_HTTPHEADER, t->headers);
		curl_easy_setopt(e, CURLOPT_POST, 1L);
		curl_easy_setopt(e, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(size));
		curl_easy_setopt(e, CURLOPT_READFUNCTION, readChunk);
		curl_easy_setopt(e, CURLOPT_READDATA, t);
		curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, keepReply);
		curl_easy_setopt(e, CURLOPT_WRITEDATA, t);
		curl_easy_setopt(e, CURLOPT_PRIVATE, t);
		curl_multi_add_handle(multi, e);
		active.push_back(t);
		return true;
	};
	auto remove = [&](Transfer *t) {
		curl_multi_remove_handle(multi, t->easy);
		curl_easy_cleanup(t->easy);
		curl_slist_free_all(t->headers);
		delete t;
		active.erase(std::find(active.begin(), active.end(), t));
	};
	auto fail = [&](int status) {
		std::lock_guard<std::mutex> lock(mutex_);
		stats_.failed = true;
		stats_.failStatus = status;
	};

	bool failed = false;
	while (!stopping_ && !failed) {
		{
			std::lock_guard<std::mutex> lock(mutex_);
			pacer_.advance(nowMs());
		}
		while (static_cast<int>(active.size()) < kInFlight) {
			if (!add()) {
				fail(0);
				failed = true;
				break;
			}
		}
		for (Transfer *t : active) {
			if (t->paused) {
				t->paused = false;
				curl_easy_pause(t->easy, CURLPAUSE_CONT);
			}
		}
		int running = 0;
		curl_multi_perform(multi, &running);
		int queued = 0;
		while (CURLMsg *msg = curl_multi_info_read(multi, &queued)) {
			if (msg->msg != CURLMSG_DONE)
				continue;
			Transfer *t = nullptr;
			curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE, reinterpret_cast<char **>(&t));
			long status = 0;
			if (msg->data.result == CURLE_OK)
				curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
			if (status == 200) {
				std::lock_guard<std::mutex> lock(mutex_);
				stats_.started = true;
			} else if (!failed) {
				// Refused (test over, too much, limit) or no answer: the test ends.
				fail(static_cast<int>(status));
				failed = true;
			}
			if (t)
				remove(t);
		}
		curl_multi_poll(multi, nullptr, 0, kLoopMs, nullptr);
	}
	while (!active.empty())
		remove(active.back());
	curl_multi_cleanup(multi);
	secrets::wipe(auth);
}

} // namespace blufox
