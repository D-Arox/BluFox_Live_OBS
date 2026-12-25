# BluFox Live for OBS

Multistream to Twitch, YouTube, Kick and custom RTMP(S) servers straight from your PC, plus your BluFox dock. Open
source (GPL-2.0-or-later), free for everyone.

Your video goes from your PC to each platform directly; it never passes through BluFox. Stream keys stay on your PC.

## What it does

- **Multistream.** Extra outputs for YouTube, Kick, Twitch and custom RTMP/RTMPS servers next to OBS's own stream.
  One *Go live* button starts OBS's stream and every platform that is switched on; *End stream* stops them together
  (after one question). Your recording is never stopped by the plugin.
- **Shares the encoder when it can.** If a platform uses the same settings as your main stream, it shares the main
  encoder (no extra CPU/GPU work). Otherwise it gets its own encoder; the plugin shows the extra load before you go
  live.
- **Per output:** resolution, bitrate, encoder, audio track, stream delay, and the canvas to stream (for example a
  vertical canvas from another plugin, on OBS 31.1 and newer). These sit behind *Advanced*; the defaults just work.
- **A dock that is a cockpit.** A header you can read from across the room (LIVE, time live, viewers) and four tabs:
  *Live*, *Scenes*, *Chat* and *Activity*. Before the stream, *Live* is a checklist (scenes, mic and camera, BluFox,
  the internet test, hotkeys), your platforms as switches, the scene to start on and one *Go live* button. While live
  it fits on one screen: the stream info line, your scenes as real pictures (the one on air has a coral ring, keys 1
  to 9 switch), up to six quick actions you choose yourself, a health strip (what each platform really sends, dropped
  frames, CPU), the latest event, *Open chat* and *End stream*. Afterwards it shows the peak viewers and the moments
  of the stream. *Scenes* has Studio Mode with preview and on air side by side, *Switch* with the transition and its
  length, and a switch for every item of the scene on air. *Activity* shows BluFox's alert queue: what plays, what
  waits, skip, pause, test, and every event with replay, shout-out and thank in chat. Stream health, recording and
  the replay buffer, hotkeys and the quick action editor open from the header's "…" menu. The dock rearranges itself
  for its width (a slim strip of icons, the standard column, two columns from 600 px), floats as a mini bar over your
  game, and opens the chat in its own window; *Docks → BluFox Live Chat* gives the chat a dock of its own. Anything
  that can't be used right now is hidden, not greyed out.
- **Dropped frames in plain language.** Per platform: is it the network, the encoder or OBS's rendering, and what to
  do about it.
- **Twitch rules.** Warns when another platform would look better than Twitch.
- **BluFox (optional).** Sign in with a code to see your channel's profile picture, viewers, chat speed, the next ad
  and raids in the dock, set the title, and make clips and markers. Everything else works without an account or when
  BluFox is down.
- **Chat in the dock (with BluFox).** Your Twitch chat and, if you turned on YouTube chat in BluFox, your YouTube chat
  in one read-only list, with the platform's logo on each line. A message a moderator deletes is marked as deleted, its
  text removed. This chat is
  **only for the dock**: the plugin never puts it into a scene, a source or your stream, because Twitch doesn't allow
  other platforms' chat on the Twitch stream.
- **Build my scenes (with BluFox Live).** Starting soon, Gameplay, Just chatting, Be right back and Ending, built in a
  new scene collection "BluFox Live" with your camera, mic and game (picked from the devices OBS sees) and your BluFox
  Live overlays. Your own scene collections are never edited. Later changes from BluFox come in by themselves (overlay
  pages) or after you press Apply (a new layout), and anything you moved in OBS stays where you put it. Windows first:
  macOS and Linux get screen capture instead of game capture. BluFox Live is open to the BluFox team only for now.
- **Internet test.** The last setup step measures your real upload: it steps up from what your platforms need to at
  most 50 Mbit/s and stops where your line can't keep up (26 seconds at most). Connected to BluFox, it uploads random
  test data to BluFox's server, which times it and throws it away (no Twitch needed); otherwise it uses a test stream
  to your own Twitch server in Twitch's bandwidth test mode (nothing appears on your channel). It then shows your
  upload, what each stream needs and how much room is left. No speed test website is used.
- **Updates.** Once a day (if enabled) the plugin looks at this repository's GitHub releases; betas only if you turn on
  *Beta versions* (on by default only when you run a beta). On Windows, *Update to vX.Y.Z* downloads the release's
  setup from GitHub, checks it against the SHA-256 published with the release (`SHA256SUMS.txt` and the release
  notes) and, after *Restart OBS to finish*, installs it silently once OBS has closed. It never updates while you are
  streaming or recording. On macOS and Linux you get a link to the release page.

## Install

Download the latest release from [Releases](https://github.com/D-Arox/BluFox_Live_OBS/releases).

| System | How | Where it goes |
|---|---|---|
| Windows | Run the installer, or unzip the `.zip` | `C:\ProgramData\obs-studio\plugins\blufox-live-obs\` (the OBS 33 plugin location) |
| Windows, portable OBS | Unzip the `.zip` | `<your portable OBS folder>\plugins\blufox-live-obs\` |
| macOS | Run the `.pkg` | `~/Library/Application Support/obs-studio/plugins/blufox-live-obs.plugin` |
| Linux (Ubuntu 26.04) | `sudo apt install ./blufox-live-obs-*.deb` | system plugin folder |
| Linux, per user | Unpack the `.tar.xz` | `~/.config/obs-studio/plugins/blufox-live-obs/` |

The Windows build uses the OBS 33 layout (`blufox-live-obs.dll` next to the `data` folder) and is not installed into
the legacy `obs-plugins` folders, which OBS 34 will stop loading. Requires OBS Studio 31.1 or newer.

Then start OBS. The setup opens once: connect BluFox or skip, add your platforms, check your upload. You find it again
under **Tools → BluFox Live setup** (or the dock's "…" menu), the platforms under **Tools → BluFox Live Platforms**,
and the dock under **Docks → BluFox Live**.

## Where do I find my stream key?

The setup links to each platform's own help page: [Twitch](https://help.twitch.tv/s/article/twitch-stream-key-faq),
[YouTube](https://support.google.com/youtube/answer/2907883),
[Kick](https://help.kick.com/en/articles/7066931-how-to-stream-on-kick-com).

## Privacy and security

Stream keys and the BluFox token are kept in your system's credential store (Windows Credential Manager, macOS
Keychain, Secret Service on Linux), never in a file. The plugin talks only to the platforms you add and, when you are
signed in, to `*.blufox-studio.com` over HTTPS, plus Twitch's image server `static-cdn.jtvnw.net` for your channel's
profile picture (without your BluFox token). BluFox Live overlay links (they carry a personal key) are kept only
inside OBS's own scene collection, as browser source URLs, and are never logged. No analytics, no tracking. Details: [SECURITY.md](SECURITY.md) and
[docs/API.md](docs/API.md).

## Code signing

Free code signing provided by SignPath.io, certificate by SignPath Foundation. See [CODE_SIGNING.md](CODE_SIGNING.md).

## Build from source

Based on the official [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate) (CMake presets, GitHub
Actions for Windows, macOS and Linux). The CI builds against the OBS, obs-deps and Qt versions pinned in
`buildspec.json`.

```sh
# Linux (Ubuntu 26.04): OBS from the OBS PPA or the Ubuntu archive
sudo apt install cmake ninja-build pkg-config build-essential obs-studio \
  qt6-base-dev qt6-base-private-dev libqt6svg6-dev libcurl4-openssl-dev libsecret-1-dev libsimde-dev
cmake --preset ubuntu-x86_64
cmake --build --preset ubuntu-x86_64

# Windows (Visual Studio 2022) and macOS (Xcode 16): dependencies are downloaded from buildspec.json
cmake --preset windows-x64   # or: cmake --preset macos
cmake --build --preset windows-x64
```

Unit tests need no OBS:

```sh
cmake -S tests -B build_tests && cmake --build build_tests && ctest --test-dir build_tests
```

See [CONTRIBUTING.md](CONTRIBUTING.md) for code style and pull requests.

## License

GPL-2.0-or-later. See [LICENSE](LICENSE).

The dock uses the fonts Inter (© The Inter Project Authors) and Space Grotesk (© The Space Grotesk Project Authors),
both under the SIL Open Font License 1.1. They ship in `data/fonts` with their licence texts and are used only inside
the dock; OBS's own font is never changed.
