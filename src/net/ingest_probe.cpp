// SPDX-License-Identifier: GPL-2.0-or-later
#include "ingest_probe.hpp"

#include "../core/url.hpp"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>

#include <curl/curl.h>

#include <atomic>
#include <chrono>
#include <thread>

namespace blufox {

namespace {
std::atomic<int> g_running{0};
std::atomic<bool> g_closing{false};
} // namespace

void waitForProbes()
{
	g_closing = true;
	for (int i = 0; i < 100 && g_running.load() > 0; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

void probeIngest(const QString &serverUrl, QObject *context, std::function<void(ProbeResult)> done)
{
	const std::string url = serverUrl.trimmed().toStdString();
	const ParsedUrl parsed = parseUrl(url);
	QPointer<QObject> ctx(context);
	auto finish = [ctx, done](ProbeResult r) {
		QMetaObject::invokeMethod(
			QCoreApplication::instance(),
			[ctx, done, r] {
				if (ctx && done)
					done(r);
			},
			Qt::QueuedConnection);
	};
	if (g_closing || !parsed.ok || (parsed.scheme != "rtmp" && parsed.scheme != "rtmps")) {
		finish(ProbeResult::BadServer);
		return;
	}
	const bool secure = parsed.scheme == "rtmps";
	const int port = parsed.port > 0 ? parsed.port : (secure ? 443 : 1935);
	// curl only connects (CURLOPT_CONNECT_ONLY): for rtmps:// it also does the
	// TLS handshake and checks the certificate, then hangs up. No request,
	// no key and no stream data ever goes out.
	const std::string target = (secure ? "https://" : "http://") + parsed.host + ":" + std::to_string(port) + "/";
	++g_running;
	std::thread([target, secure, finish] {
		CURL *curl = curl_easy_init();
		if (!curl) {
			--g_running;
			finish(ProbeResult::Unreachable);
			return;
		}
		curl_easy_setopt(curl, CURLOPT_URL, target.c_str());
		curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 1L);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
		if (secure) {
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef _WIN32
			curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
#endif
		}
		const CURLcode code = curl_easy_perform(curl);
		curl_easy_cleanup(curl);
		--g_running;
		finish(code == CURLE_OK ? ProbeResult::Reached : ProbeResult::Unreachable);
	}).detach();
}

} // namespace blufox
