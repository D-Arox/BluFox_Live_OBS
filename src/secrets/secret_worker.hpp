// SPDX-License-Identifier: GPL-2.0-or-later
// Runs credential store calls on their own thread. The first access can open
// a system prompt (create/unlock a keyring, allow Keychain access) and must
// never freeze OBS's UI. Callbacks run on the Qt main thread.
#pragma once

#include <QObject>
#include <QPointer>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace blufox::secrets {

class Worker {
public:
	static Worker &instance();

	void start();
	// Cancels a pending prompt where the platform allows it, then joins.
	void shutdown();

	void store(const std::string &account, std::string secret, QObject *context, std::function<void(bool)> done);
	void load(const std::string &account, QObject *context, std::function<void(std::optional<std::string>)> done);
	void remove(const std::string &account, QObject *context = nullptr, std::function<void(bool)> done = {});
	void available(QObject *context, std::function<void(bool)> done);

private:
	Worker() = default;
	struct Job {
		std::function<void()> run;
	};
	void post(std::function<void()> run);
	void loop();

	std::mutex mutex_;
	std::condition_variable cv_;
	std::deque<Job> jobs_;
	std::thread thread_;
	bool started_ = false;
	bool stopping_ = false;
};

} // namespace blufox::secrets
