// SPDX-License-Identifier: GPL-2.0-or-later
// The Windows self-update: "Update to vX.Y.Z" downloads the release's
// setup, checks its SHA-256 against the checksums published with the
// release, and after "Restart OBS to finish" runs it silently once OBS has
// closed. macOS and Linux keep the link to the release page.
//
// Where it may connect (nothing else, https on port 443 only):
//   api.github.com          the release's asset list and notes
//   github.com              /D-Arox/BluFox_Live_OBS/releases/download/<tag>/<file>
//   objects.githubusercontent.com or release-assets.githubusercontent.com   the one redirect GitHub answers with
// Nothing runs unless the checksum matches. Never while streaming or
// recording.
#pragma once

#include "../core/update.hpp"

#include <QObject>
#include <QString>

#include <atomic>
#include <memory>
#include <string>

namespace blufox {

class Updater : public QObject {
	Q_OBJECT

public:
	enum class State {
		Idle,
		Fetching,    // reading the release
		Downloading, // progress() is 0..100
		Ready,       // verified, waiting for "Restart OBS to finish"
		Waiting,     // the installer was started and asks for permission
		Failed,      // errorKey() says why
	};

	static Updater &instance();
	// True on Windows. Elsewhere the UI links to the release page instead.
	static bool supported();

	State state() const { return state_; }
	int progress() const { return progress_; }
	QString tag() const { return tag_; }
	QString errorKey() const { return errorKey_; }
	// Why an update can't run right now (None: it can).
	UpdateBlock block() const;

	// Downloads and verifies the setup of 'tag'.
	void start(const QString &tag);
	void cancel();
	// Starts the verified setup and closes OBS. 'reopenObs': the setup
	// opens OBS again when it is done.
	void installAndRestart(bool reopenObs);
	// Removes setups left over from earlier updates.
	void cleanUp();
	void shutdown();

signals:
	void changed();

private:
	Updater() = default;
	void setState(State s, const QString &errorKey = QString());
	void fetchRelease();
	void downloadChecksums(const std::string &notes, bool hasAsset);
	void downloadSetup(const std::string &fromAsset, const std::string &fromNotes);
	void watchInstaller();

	State state_ = State::Idle;
	int progress_ = 0;
	QString tag_;
	QString errorKey_;
	QString path_;
	std::string expected_;
	int generation_ = 0;
	std::shared_ptr<std::atomic<bool>> abort_;
	void *event_ = nullptr;   // HANDLE: the setup sets it once it runs elevated
	void *process_ = nullptr; // HANDLE: the setup's first process
	int watchTicks_ = 0;
};

} // namespace blufox
