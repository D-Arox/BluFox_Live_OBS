# Security

BluFox Live for OBS runs inside OBS while you are live, holds your stream keys and can talk to BluFox. This page says
what it does to keep that safe, where its limits are, and how to report a problem.

## Reporting a vulnerability

Please **do not open a public issue** for security problems. Use GitHub's private reporting instead:
[Report a vulnerability](https://github.com/D-Arox/BluFox_Live_OBS/security/advisories/new) (Security tab →
"Report a vulnerability"). Include what you found, how to reproduce it and the plugin, OBS and OS versions.

You will get an answer within 7 days. Fixes for confirmed issues are released as soon as they are ready, and you are
credited in the release notes unless you prefer not to be. Only the latest release gets security fixes.

## What the plugin does

### Sign-in by code (OAuth 2.0 Device Authorization Grant, RFC 8628)

You never type a BluFox password into OBS. The plugin asks BluFox for a short code, you confirm it in your browser at
`stream.blufox-studio.com/connect`, and the plugin then receives a token. The plugin sends only the platform
(`windows`/`macos`/`linux`) and the OBS and plugin versions with the request. See [docs/API.md](docs/API.md).

### The token

- The token (it starts with `bflo_`) only works on the plugin's own API routes. It can read your channel's dashboard
  numbers and its chat (read only), set the stream title, report Go Live / End, make a clip and set a marker. It
  can't change settings, moderate or see payment details.
- It is stored only in the operating system's credential store: Windows Credential Manager, the macOS Keychain, or
  the Secret Service on Linux (GNOME Keyring, KWallet) through libsecret. Never in a settings file, never in a log.
- "Disconnect" in the plugin revokes it on the server and deletes it locally. You can also revoke it in BluFox under
  **Settings → Connected apps**; the plugin notices the next time it calls BluFox and deletes its copy.
- Tokens expire after 365 days.

### HTTPS only, BluFox domains only

All network access of the plugin itself goes through one small HTTP client that:

- refuses anything that is not `https://` on port 443,
- refuses any host that is not on the allowlist (`*.blufox-studio.com` for BluFox; exactly `api.github.com` for the
  update check; exactly `static-cdn.jtvnw.net` for the channel's profile picture),
- refuses any request that would carry the BluFox token to a host that is not `*.blufox-studio.com`, so the token can
  never reach the update check or the image server,
- never follows redirects, verifies certificates and requires TLS 1.2 or newer,
- caps responses at 1 MiB and runs on its own thread, so a slow server can't freeze OBS.

Two narrow exceptions, both on Windows or on your own action only:

- **The update download** (Windows) uses its own transfer: the first request must be exactly
  `https://github.com/D-Arox/BluFox_Live_OBS/releases/download/<tag>/<file>`, and the only redirect it follows (by
  hand, after checking it) is to `https://objects.githubusercontent.com/...`. Port 443, TLS 1.2+, certificates
  verified, 64 MiB cap. See *Updates* below.
- **Settings › a platform › Test connection** opens a TCP connection to that platform's own ingest server (with the
  TLS handshake and certificate check for `rtmps://`) and closes it. Nothing is sent: no key, no video, no request.

The allowlist parser is strict (no user info, no backslashes, no percent-encoded or IP hosts) and has its own unit
tests ([tests/test_allowlist.cpp](tests/test_allowlist.cpp)).

### The profile picture

The dock shows your channel's Twitch profile picture. The plugin loads it only when the address BluFox sends is on
`https://static-cdn.jtvnw.net/` (Twitch's image server, port 443), with a plain GET and without the BluFox token. It
accepts at most 512 KiB, only `image/png` or `image/jpeg` whose bytes really are a PNG or JPEG, and at most 1024×1024
pixels. Anything else is dropped and the dock shows the first letter of the channel's name instead.

### The chat in the dock

The dock can show your Twitch and YouTube chat from BluFox in one read-only list (`GET chat`, see
[docs/API.md](docs/API.md)). It is drawn as plain text in the dock; nothing in a chat message is treated as markup, a
link or an image, and the chat view loads no resources but the plugin's own platform icons. **It is for the dock only.**
The plugin registers no OBS source for it and has no way to add it to a scene or an output, because Twitch's Terms of
Service forbid showing merged chat of other platforms on the Twitch stream. BluFox is only asked for chat while the
chat is open in a visible dock.

### The upload test

The setup can measure your upload. It never uses a third-party speed test service, and it never runs while anything
is live (a stream that starts ends it at once). It ramps up like this: it starts at what your platforms need together,
steps up by half every 3 seconds while the line keeps up, to at most 50 Mbit/s, and stops at the first step your line
can't carry cleanly (26 seconds at most).

**With BluFox (the default when the plugin is connected to BluFox).** The plugin uploads random test data to BluFox's
own server (`api.blufox-studio.com`, the same host and token rules as every BluFox request: https only, no redirects).
The server counts how fast it arrives and discards it immediately; nothing of it is stored or logged, and your IP
address is used only to limit how often the check can run. No stream key is involved, so this works without Twitch.

**With Twitch (when the plugin isn't connected, or BluFox's server can't be reached).** The plugin sends a test stream
to your own Twitch ingest server with your Twitch stream key plus `?bandwidthtest=true` (Twitch's bandwidth test mode:
Twitch takes the video and does not show it on your channel). It uses OBS's own stream settings when they are Twitch,
otherwise a Twitch platform you added here. Only one of the two runs, never both.

- The Twitch test only runs against Twitch's own ingest servers (`*.twitch.tv`, `*.contribute.live-video.net`),
  because on any other server a test would be a real, public stream.
- The Twitch key goes only to that Twitch server, as for a normal stream, and is wiped from the plugin's memory
  afterwards. Nothing about the Twitch test goes to BluFox.
- You can always type your upload in yourself instead.

### Stream keys never go to BluFox

- Stream keys are stored only in the OS credential store, under "BluFox Live for OBS". The settings file
  (`blufox-live.json` in OBS's plugin config folder) has no key field; a unit test checks that.
- A key is read from the store only when its output starts (or when you run the upload test with a Twitch platform
  added here), handed to OBS's own RTMP output for that platform, and sent only to that platform's ingest server.
- Nothing about your outputs (keys, servers, settings) is ever sent to BluFox. The Go Live / End report contains only
  `{"state":"live"}` or `{"state":"ended"}`.
- Credential store calls run on their own thread, so a keyring or Keychain prompt never freezes OBS.

### Updates

Once a day (you can turn it off in Settings) the plugin reads the list of this repository's GitHub releases from
`api.github.com`. Pre-releases count only when *Beta versions* is on (off by default, unless the running version is
itself a pre-release). Only tags, flags and asset names are read; links are built by the plugin from the tag.

- **macOS and Linux:** you get a link to the release page. Nothing is downloaded.
- **Windows:** *Update to vX.Y.Z* (dock "…" menu or Settings) downloads that release's
  `BluFox-Live-OBS-windows-x64-setup.exe` from GitHub (hosts above), and reads the SHA-256 for that file from the
  release's `SHA256SUMS.txt` and from the release notes. The setup is only kept when its SHA-256 matches; if both are
  published they must agree, and if none is published nothing is downloaded. The file is hashed again right before it
  runs. *Restart OBS to finish* starts it with `/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS`; Windows asks
  for permission as for any installer, the setup signals the plugin once it runs, waits for OBS to close and opens OBS
  again afterwards if you leave that ticked.
- **Never while live.** No update is offered or started while OBS streams (its own stream or any platform here) or
  records, because closing OBS would end it; an update that finished downloading waits until both have ended. The dock
  and Settings say why.

The checksum protects against a broken or swapped download, not against someone who controls this GitHub repository;
code signing (see [CODE_SIGNING.md](CODE_SIGNING.md)) is what ties the setup to its publisher.

## Limits you should know about

- **Memory.** While an output runs, its key is in OBS's memory (OBS's RTMP output needs it). The plugin wipes its own
  copies when it is done, but copies made inside Qt or libobs are outside its control. Anything that can read OBS's
  memory can read the key; that is true for OBS's own stream key too.
- **No credential store.** On a Linux system without a Secret Service the plugin can't save keys. It tells you so and
  keeps them only until OBS closes. It never falls back to a plain-text file.
- **rtmp:// servers.** If you enter an `rtmp://` (not `rtmps://`) server, the platform receives the key unencrypted.
  The plugin warns you; Kick only accepts `rtmps://`.
- **OBS's own stream.** The main stream (usually Twitch) is configured and stored by OBS itself, not by this plugin.
  The upload test reads its server and key from OBS only when you start the test and OBS's stream is Twitch, and sends
  them only to that Twitch server.
- **macOS Keychain prompts.** Builds that are not code-signed may make macOS ask again for Keychain access after an
  update.
- **Your scenes are your scenes.** The plugin can't stop a browser source in your scene from showing something.

## Build and release integrity

- The source is public under GPL-2.0-or-later; anyone can check what the plugin sends.
- Release builds are made only by GitHub Actions on GitHub-hosted runners from this public repository. Pull requests
  run with `pull_request` (not `pull_request_target`), read-only permissions and no secrets. Third-party actions are
  pinned to commit SHAs.
- Windows installers are signed through SignPath Foundation once the project is approved; see
  [CODE_SIGNING.md](CODE_SIGNING.md). Each release lists SHA-256 checksums.
