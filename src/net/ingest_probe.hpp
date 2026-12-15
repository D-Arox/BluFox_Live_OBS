// SPDX-License-Identifier: GPL-2.0-or-later
// Settings › a platform's "…" › Test connection: opens a connection to the
// platform's own ingest server (TCP, plus the TLS handshake with
// certificate check for rtmps://) and closes it again. Nothing is sent: no
// stream key, no video, no request. Runs off the UI thread.
#pragma once

#include <QObject>
#include <QString>

#include <functional>

namespace blufox {

enum class ProbeResult {
	Reached,     // the server answered (and its certificate is valid for rtmps://)
	Unreachable, // no connection (name, network or firewall)
	BadServer,   // the address is not a usable rtmp(s):// server
};

void probeIngest(const QString &serverUrl, QObject *context, std::function<void(ProbeResult)> done);

// At OBS exit: waits (at most a few seconds) for running probes to end, so
// curl is not cleaned up under them.
void waitForProbes();

} // namespace blufox
