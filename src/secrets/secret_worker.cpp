// SPDX-License-Identifier: GPL-2.0-or-later
#include "secret_worker.hpp"
#include "credential_store.hpp"

#include <QCoreApplication>
#include <QMetaObject>

#include <memory>

namespace blufox::secrets {

namespace {

template<typename F> void toMainThread(QPointer<QObject> context, bool needsContext, F &&f)
{
	QCoreApplication *app = QCoreApplication::instance();
	if (!app)
		return;
	QMetaObject::invokeMethod(
		app,
		[context, needsContext, f = std::forward<F>(f)]() mutable {
			if (needsContext && !context)
				return;
			f();
		},
		Qt::QueuedConnection);
}

} // namespace

Worker &Worker::instance()
{
	static Worker worker;
	return worker;
}

void Worker::start()
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (started_)
		return;
	stopping_ = false;
	started_ = true;
	resetCancel();
	thread_ = std::thread([this] { loop(); });
}

void Worker::shutdown()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!started_)
			return;
		stopping_ = true;
		jobs_.clear(); // queued secrets are dropped (and freed) unprocessed
	}
	cancelPending();
	cv_.notify_all();
	if (thread_.joinable())
		thread_.join();
	std::lock_guard<std::mutex> lock(mutex_);
	started_ = false;
}

void Worker::post(std::function<void()> run)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!started_ || stopping_)
			return;
		jobs_.push_back(Job{std::move(run)});
	}
	cv_.notify_one();
}

void Worker::loop()
{
	while (true) {
		Job job;
		{
			std::unique_lock<std::mutex> lock(mutex_);
			cv_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
			if (stopping_)
				return;
			job = std::move(jobs_.front());
			jobs_.pop_front();
		}
		job.run();
	}
}

void Worker::store(const std::string &account, std::string secret, QObject *context, std::function<void(bool)> done)
{
	auto value = std::make_shared<std::string>(std::move(secret));
	QPointer<QObject> ctx(context);
	const bool needsContext = context != nullptr;
	post([account, value, ctx, needsContext, done] {
		const bool ok = secrets::store(account, *value);
		wipe(*value);
		if (done)
			toMainThread(ctx, needsContext, [done, ok] { done(ok); });
	});
}

void Worker::load(const std::string &account, QObject *context, std::function<void(std::optional<std::string>)> done)
{
	QPointer<QObject> ctx(context);
	const bool needsContext = context != nullptr;
	post([account, ctx, needsContext, done] {
		auto value = std::make_shared<std::optional<std::string>>(secrets::load(account));
		toMainThread(ctx, needsContext, [done, value] {
			if (done)
				done(std::move(*value));
			if (value->has_value())
				wipe(**value);
		});
	});
}

void Worker::remove(const std::string &account, QObject *context, std::function<void(bool)> done)
{
	QPointer<QObject> ctx(context);
	const bool needsContext = context != nullptr;
	post([account, ctx, needsContext, done] {
		const bool ok = secrets::remove(account);
		if (done)
			toMainThread(ctx, needsContext, [done, ok] { done(ok); });
	});
}

void Worker::available(QObject *context, std::function<void(bool)> done)
{
	QPointer<QObject> ctx(context);
	const bool needsContext = context != nullptr;
	post([ctx, needsContext, done] {
		const bool ok = secrets::available();
		if (done)
			toMainThread(ctx, needsContext, [done, ok] { done(ok); });
	});
}

} // namespace blufox::secrets
