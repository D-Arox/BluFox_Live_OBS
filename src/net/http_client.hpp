// SPDX-License-Identifier: GPL-2.0-or-later
// A small HTTPS client on one worker thread (libcurl).
//
// Every request is checked against an allowlist before anything is sent:
// https only, port 443, allowed hosts only. Redirects are never followed, so
// a response can not send the client anywhere else. Responses are capped at
// 1 MiB (or less, per request). The BluFox token is only ever sent to a
// BluFox host: a request with a token to any other host is refused.
// Callbacks always run on the Qt main thread.
#pragma once

#include <QObject>
#include <QPointer>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace blufox {

struct HttpRequest {
	std::string method = "GET"; // "GET", "POST", "PUT", "PATCH" or "DELETE"
	std::string url;
	std::string body;        // JSON for POST, PUT and PATCH
	std::string bearerToken; // sent as "Authorization: Bearer ..." when not empty
	std::string accept = "application/json";
	std::vector<std::string> allowlist;
	size_t maxBytes = 1024 * 1024; // larger responses fail; never above 1 MiB
};

struct HttpResponse {
	int status = 0; // HTTP status, 0 when the request did not complete
	std::string body;
	std::string error; // transport error, or "blocked" when the allowlist refused it
	int retryAfterSeconds = -1;
	std::string contentType; // the response's Content-Type header, as sent
};

class HttpClient {
public:
	using Callback = std::function<void(const HttpResponse &)>;

	static HttpClient &instance();

	// 'context' guards the callback: if it is gone when the response arrives,
	// the callback is dropped.
	void send(HttpRequest request, QObject *context, Callback callback);

	void start();
	void shutdown();

	static std::string userAgent();

private:
	HttpClient() = default;
	struct Job {
		HttpRequest request;
		QPointer<QObject> context;
		Callback callback;
	};
	void run();
	HttpResponse perform(const HttpRequest &request);

	std::mutex mutex_;
	std::condition_variable cv_;
	std::deque<Job> jobs_;
	std::thread thread_;
	bool stopping_ = false;
	bool started_ = false;
};

} // namespace blufox
