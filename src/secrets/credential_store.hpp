// SPDX-License-Identifier: GPL-2.0-or-later
// The only place where stream keys and the BluFox token are kept on disk is
// the operating system's credential store:
//   Windows: Credential Manager (CredWriteW, CRED_TYPE_GENERIC)
//   macOS:   the login Keychain (SecItem, kSecClassGenericPassword)
//   Linux:   the Secret Service through libsecret (GNOME Keyring, KWallet, ...)
// Call these only from secrets::Worker (secret_worker.hpp): they can block
// while the system shows a prompt.
// There is no plain-text fallback. If the store is not available, secrets are
// kept in memory for this OBS session only and the user is told so.
#pragma once

#include <optional>
#include <string>

namespace blufox::secrets {

// Service name used for every entry. Account names are "blufox-token" and
// "stream-key:<destination id>".
constexpr const char *kService = "BluFox Live for OBS";

bool store(const std::string &account, const std::string &secret);
std::optional<std::string> load(const std::string &account);
bool remove(const std::string &account);

// Whether the platform store answered at all (used for a warning in Settings).
bool available();

// Cancels a credential store call that waits for a system prompt, where the
// platform supports it (libsecret). Used at shutdown. resetCancel() re-arms.
void cancelPending();
void resetCancel();

// Overwrites the bytes of a string before it is released. Best effort only:
// copies made by Qt or libobs are not covered.
void wipe(std::string &s);

} // namespace blufox::secrets
