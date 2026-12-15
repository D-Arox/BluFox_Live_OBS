// SPDX-License-Identifier: GPL-2.0-or-later
#include "config.hpp"

#include "../secrets/credential_store.hpp"
#include "../secrets/secret_worker.hpp"

#include <plugin-support.h>
#include <obs-module.h>
#include <util/bmem.h>

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QUuid>

#include <memory>

namespace blufox {

namespace {

std::string account(const QString &id)
{
	return "stream-key:" + id.toStdString();
}

QString configFile()
{
	char *path = obs_module_config_path("blufox-live.json");
	QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

} // namespace

Config &Config::instance()
{
	static Config config;
	return config;
}

void Config::load()
{
	ConfigData data;
	if (loadConfigFile(configFile(), data))
		static_cast<ConfigData &>(*this) = data;
	else
		static_cast<ConfigData &>(*this) = ConfigData();
}

bool Config::save() const
{
	const bool ok = saveConfigFile(configFile(), *this);
	if (!ok)
		obs_log(LOG_WARNING, "could not write the settings file");
	return ok;
}

Destination *Config::find(const QString &id)
{
	for (auto &d : destinations)
		if (d.id == id)
			return &d;
	return nullptr;
}

const Destination *Config::find(const QString &id) const
{
	return const_cast<Config *>(this)->find(id);
}

QString Config::newId()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void Config::setKey(const QString &id, std::string key, QObject *context, std::function<void(bool)> done)
{
	hasKeyCache_[id] = !key.empty();
	secrets::wipe(sessionOnlyKeys_[id]);
	sessionOnlyKeys_[id] = key;
	const bool hadContext = context != nullptr;
	QPointer<QObject> ctx(context);
	secrets::Worker::instance().store(account(id), std::move(key), nullptr,
					  [this, id, ctx, hadContext, done](bool ok) {
						  if (ok) {
							  auto it = sessionOnlyKeys_.find(id);
							  if (it != sessionOnlyKeys_.end()) {
								  secrets::wipe(it->second);
								  sessionOnlyKeys_.erase(it);
							  }
						  }
						  if (done && (!hadContext || ctx))
							  done(ok);
					  });
}

void Config::key(const QString &id, QObject *context, std::function<void(std::string)> done) const
{
	auto it = sessionOnlyKeys_.find(id);
	if (it != sessionOnlyKeys_.end()) {
		std::string copy = it->second;
		QPointer<QObject> ctx(context);
		QMetaObject::invokeMethod(
			QCoreApplication::instance(),
			[ctx, done, copy]() mutable {
				if (ctx && done)
					done(copy);
				secrets::wipe(copy);
			},
			Qt::QueuedConnection);
		return;
	}
	secrets::Worker::instance().load(account(id), context, [this, id, done](std::optional<std::string> value) {
		hasKeyCache_[id] = value.has_value() && !value->empty();
		std::string k = value ? *value : std::string();
		if (value)
			secrets::wipe(*value);
		if (done)
			done(k);
		secrets::wipe(k);
	});
}

bool Config::hasKey(const QString &id) const
{
	auto cached = hasKeyCache_.find(id);
	return cached != hasKeyCache_.end() && cached->second;
}

bool Config::keyIsSessionOnly(const QString &id) const
{
	return sessionOnlyKeys_.count(id) > 0;
}

void Config::removeKey(const QString &id)
{
	secrets::Worker::instance().remove(account(id));
	hasKeyCache_[id] = false;
	auto it = sessionOnlyKeys_.find(id);
	if (it != sessionOnlyKeys_.end()) {
		secrets::wipe(it->second);
		sessionOnlyKeys_.erase(it);
	}
}

void Config::warmUp(QObject *context, std::function<void()> done)
{
	auto remaining = std::make_shared<int>(static_cast<int>(destinations.size()) + 1);
	auto finishOne = [remaining, done] {
		if (--*remaining == 0 && done)
			done();
	};
	for (const Destination &d : destinations) {
		const QString id = d.id;
		secrets::Worker::instance().load(account(id), context,
						 [this, id, finishOne](std::optional<std::string> v) {
							 hasKeyCache_[id] = v.has_value() && !v->empty();
							 if (v)
								 secrets::wipe(*v);
							 finishOne();
						 });
	}
	// One more round trip to learn whether a store exists at all.
	secrets::Worker::instance().available(context, [this, finishOne](bool ok) {
		storeAvailable_ = ok;
		finishOne();
	});
}

void Config::wipeSessionKeys()
{
	for (auto &entry : sessionOnlyKeys_)
		secrets::wipe(entry.second);
	sessionOnlyKeys_.clear();
}

} // namespace blufox
