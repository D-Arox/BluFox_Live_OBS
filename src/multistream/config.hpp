// SPDX-License-Identifier: GPL-2.0-or-later
// Plugin settings (see config_data.hpp) plus access to the stream keys in
// the OS credential store (see secrets/credential_store.hpp).
#pragma once

#include "config_data.hpp"

#include <QObject>
#include <QString>
#include <QVector>

#include <functional>
#include <map>
#include <string>

namespace blufox {

class Config : public ConfigData {
public:
	static Config &instance();

	void load();
	bool save() const;

	Destination *find(const QString &id);
	const Destination *find(const QString &id) const;
	static QString newId();

	// Stream keys. All credential store access runs on secrets::Worker, so a
	// keyring or Keychain prompt never freezes OBS.
	//
	// setKey keeps the key in memory right away (so it can be used at once)
	// and drops that copy when the store confirms it saved it. If the store
	// refuses, the key stays in memory for this OBS session only and
	// 'done(false)' is called.
	void setKey(const QString &id, std::string key, QObject *context = nullptr,
		    std::function<void(bool)> done = {});
	// Calls 'done' on the main thread with the key, or an empty string.
	void key(const QString &id, QObject *context, std::function<void(std::string)> done) const;
	// From a cache filled at startup and on every change; never blocks.
	bool hasKey(const QString &id) const;
	bool keyIsSessionOnly(const QString &id) const;
	void removeKey(const QString &id);
	void wipeSessionKeys();
	// Fills the hasKey cache and checks that a credential store exists.
	void warmUp(QObject *context, std::function<void()> done = {});
	bool storeAvailable() const { return storeAvailable_; }

private:
	Config() = default;
	std::map<QString, std::string> sessionOnlyKeys_;
	// Whether a key is stored, so the UI does not ask the credential store
	// (which can block or prompt) on every repaint.
	mutable std::map<QString, bool> hasKeyCache_;
	bool storeAvailable_ = true;
};

} // namespace blufox
