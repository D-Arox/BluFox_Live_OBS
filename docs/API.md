# The BluFox API this plugin uses

The authoritative contract lives in the BluFox main repository (`packages/shared/OBS_API.md`). This page lists exactly
what this plugin sends and reads, so anyone can check it against the code in
[`src/net/blufox_api.cpp`](../src/net/blufox_api.cpp). Everything here is optional: multistreaming works when you
are signed out or when BluFox can't be reached.

Base URL: `https://api.blufox-studio.com/api/v1/obs/`

The HTTP client ([`src/net/http_client.cpp`](../src/net/http_client.cpp)) refuses every URL that is not `https://`,
port 443, on `*.blufox-studio.com`. It never follows redirects. The base URL can be changed for development with the
environment variable `BLUFOX_LIVE_API_BASE`, but only to another `https://*.blufox-studio.com/` address.

Every request carries `User-Agent: BluFoxLiveOBS/<version>` and nothing else that identifies the PC.

## Connecting: OAuth 2.0 Device Authorization Grant (RFC 8628)

### `POST device/code` (no authentication)

```json
{ "client_id": "blufox-live-obs", "platform": "windows", "obs_version": "32.1.0", "plugin_version": "0.1.0" }
```

`platform` is `windows`, `macos` or `linux`. The versions are cut to 32 characters of letters, digits, space and
`. _ + ( ) -`. No host name, no user name, no hardware id.

The plugin reads `device_code`, `user_code`, `verification_uri`, `verification_uri_complete`, `expires_in` and
`interval`. It shows `user_code` and `verification_uri`; "Open in browser" opens `verification_uri_complete` (the person
still confirms on the page). Both URIs must pass the allowlist, otherwise the sign-in stops.

### `POST device/token` (no authentication)

```json
{ "grant_type": "urn:ietf:params:oauth:grant-type:device_code", "device_code": "…", "client_id": "blufox-live-obs" }
```

Polled every `interval` seconds until the code expires.

| Answer | What the plugin does |
|---|---|
| `200 {"access_token":"bflo_…","token_type":"Bearer",…}` | Checks the `bflo_` prefix and `Bearer` type, saves the token in the OS credential store, stops polling |
| `400 {"error":"authorization_pending"}` | Keeps polling |
| `400 {"error":"slow_down"}` | Uses the `interval` from the answer, or adds 5 s, and keeps polling |
| `400 {"error":"access_denied"}` | Stops: "The sign-in was declined in the browser" |
| `400 {"error":"expired_token"}` | Stops: "The code expired" |
| `400 {"error":"invalid_client"}` / `unsupported_grant_type` | Stops |
| network error, `429`, `5xx` | Keeps polling (5 s slower) until the code expires |

The token is never written to a settings file or a log.

## With the token

Every call sends `Authorization: Bearer bflo_…`. A `401` on any call means the token was revoked (for example in
**Settings → Connected apps**) or expired: the plugin deletes it from the credential store, the dock shows
"BluFox was disconnected – Connect again", and multistreaming keeps going.

| Route | Scope | Sent | Read | When |
|---|---|---|---|---|
| `GET channel` | `channel:read` | nothing | see below | every 20 s while OBS runs and you are connected |
| `POST channel/title` | `channel:title` | `{"title":"…"}` (1–140 characters) | `200 {"ok":true}` | "Set title…" in the dock |
| `POST stream` | `stream:report` | `{"state":"live"}` / `{"state":"ended"}` | `200 {"ok":true}` | when the first output goes live / the last one stops |
| `POST clip` | `clip` | no body | `200 {"ok":true,…}` | "Clip" in the dock |
| `POST marker` | `marker` | `{}` | `200 {"ok":true,…}` | "Marker" in the dock |
| `GET chat?after=<cursor>` | `chat:read` | nothing | see below | while the dock's chat is open and the dock is visible |
| `GET layout` | `overlays:read` | nothing | see below | "Build my scenes", then about once a minute while its scenes exist |
| `GET alerts/queue` | `alerts:read` | nothing | see "Alert queue" below | every 2 s while the dock shows the queue (Activity, the live screen), every 15 s behind other tabs while live |
| `POST alerts/skip` | `alerts:control` | `{"qid":"…"}` or `{}` | the queue | "Skip" in Activity |
| `PUT alerts/pause` | `alerts:control` | `{"paused":true\|false}` | `{"paused":…}` | "Pause queue", the Pause alerts action |
| `POST alerts/replay` | `alerts:control` | `{"qid":"…"}` | the queue | "Replay alert" on an event, the Replay alert action |
| `POST alerts/test` | `alerts:control` | `{"kind":"follow"}` | the queue | "Test", the Test alert action and check |
| `POST alerts/brb` | `alerts:control` | `{"on":true\|false}` | `{"brb","paused","sceneId","countdownEndsAt"}` | the BRB action (the plugin also switches OBS to the BRB scene) |
| `POST ads/commercial` | `controls` | `{"length":30…180}` | `{"ok","length","retryAfter"}` | the Run ad action |
| `POST shoutout` | `controls` | `{"qid":"…"}` (the alert's user) | `{"ok":true}` | "Shout-out" on an event or the raid card |
| `POST chat/thank` | `chat:send` | `{"qid":"…"}` | `{"ok","messageId","text"}` | "Thank in chat" on an event or the raid card |
| `POST speedtest/start` | – | no body | `200 {"testId","maxSeconds","maxBytes","chunkBytes","ceilingKbps"}` | the setup's internet check, when you start it |
| `POST speedtest/<testId>/chunk?step=<n>` | – | random test data (`application/octet-stream`) | `200 {"bytes","ms"}` | during that check only |
| `POST speedtest/<testId>/finish` | – | no body | `200 {"steps":[{"step","kbps",…}],"totalBytes"}` | at its end |
| `POST token/revoke` | – | `{}` with the token as Bearer | always `200` | "Disconnect" in Settings |

`GET channel` fields the dock uses: `channel.displayName` (or `channel.login`), `live`, `startedAt`, `title`,
`viewers`, `chatPerMinute`, `nextAdAt`, `momentsToday`, `lastRaid.{at,viewers,from}`, `can.{title,clip,marker}`, and,
when BluFox sends them, `category.{id,name,boxArtUrl}` and `tags[]`. The box art (Twitch's `box_art_url` template) is
loaded like the profile picture: only from `https://static-cdn.jtvnw.net/…`, without the token, PNG or JPEG, at most
512 KiB. It is kept in memory and as a PNG under the plugin's settings folder (`boxart/`, named by a hash of its link).
`null` means unknown and is shown as "—", never as 0. `lastRaid.from` is `null` for now, so the dock shows
"Raid (38 viewers)". Buttons whose `can.*` is `false` are hidden or disabled.

`channel.profileImageUrl` is loaded only when it is `https://static-cdn.jtvnw.net/…` (port 443), through a separate
image allowlist that contains only that host: a plain GET with `Accept: image/png, image/jpeg`, **without** the
`Authorization` header (the HTTP client refuses to send the token to any host but `*.blufox-studio.com`). At most
512 KiB; the `Content-Type` must be `image/png` or `image/jpeg` and match the file's first bytes; at most
1024×1024 pixels. When it is `null` or anything fails, the dock shows the first letter of `displayName`.

### Alert queue (`alerts/*`) and dock actions

The contract is BluFox's (`packages/shared/src/live-alert-queue.ts`). The plugin reads `rev`, `serverNow`, `paused`,
`brb`, `obsOpen`, `now`, `next[]`, `waiting` and `played[]`; of each entry `qid`, `eventId`, `kind`, `platform`,
`user.{login,name}`, `label`, `detail.{tier,months,viewers,bits,amount,amountText,reward,game}`, `message`,
`durationMs`, `enqueuedAt`, `startedAt`, `endedAt`, `etaMs`, `test`, `replay`. Strings are length-capped, at most 60
entries per list are kept, and nothing of it is written to disk or the log. The progress of what is playing is
corrected for the clock difference with `serverNow`. `403 {"error":"insufficient_scope"}` (a connection made before
the queue existed) shows "Connect BluFox again" and stops polling; other `403`s hide the queue; network errors, `404`,
`429` and `5xx` are retried, slower each time. Errors of the action routes are shown in plain language as below
(`409 no_alerts`, `409 chat_connect`, `409 missing_scope` included).

Routes the dock would use but BluFox doesn't have yet (category search, title/category/tags on every platform,
chat settings, sending and moderating chat, posting highlights, polls and the other quick actions) are not called:
the dock hides what they would do.

### `GET chat?after=<cursor>`: the dock's chat

A read-only list of the channel's Twitch chat and, when YouTube chat is on in BluFox, its YouTube chat. **Dock only:**
the plugin shows it in its dock and never makes it an OBS source or puts it into a scene or an output (Twitch's Terms
of Service forbid merged chat of other platforms on the Twitch stream).

- Polled only while the chat section is open and the dock is visible. The first call has no `after`; later calls send
  the last `cursor` (digits only). The next call comes after `pollMs` (kept between 2 and 60 seconds, longer after
  errors).
- Read: `lines[]` (`id`, `platform` = `twitch`/`youtube`, `at`, `name`, `color`, `text`, `bot`), `removed[]`
  (`platform`, `id`: lines a moderator deleted, taken out of the dock), `cursor`, `chatOn` (false: BluFox's chat bot
  is off, "no Twitch chat arrives"), `platforms.youtube`, `pollMs`. Lines already shown are not added twice; the dock
  keeps the newest 200. Names, texts and ids are length-capped; a `color` that is not `#rrggbb` is ignored and every
  name colour is adjusted to stay readable on the OBS theme.
- `403 {"error":"insufficient_scope"}`: the connection was made before `chat:read` existed; the dock asks to connect
  BluFox again (every other route keeps working). Other `403`: "Your role on this channel doesn't allow reading its
  chat here". Network errors, `429` and `5xx`: retried, slower each time.
- Nothing from the chat is stored on the PC or written to the log.

### `GET layout`: "Build my scenes" and "Send to OBS"

The channel's BluFox Live overlays for the scene builder (BluFox Live is open to the BluFox team only; for everyone else
the token routes answer `403 live_unavailable`, `GET channel` never succeeds, and every way into the scene builder is
hidden).

- Read: `version` (grows with every **Send to OBS** on the web; 0: never sent), `overlaysChangedAt`, `links`, and
  `overlays[]` (`id`, `kind` = `alerts`/`goal`/`chat`/`events`/`leaderboard`, `name`, `enabled`, `url`,
  `combinedChat`). Unknown kinds, bad ids (`[A-Za-z0-9_-]{1,40}`), repeated ids and everything past 50 overlays are
  dropped; names are cut to 64 characters without control characters.
- `url` is the overlay's private page. It is used only when it is `https://<…>.blufox-studio.com/o/<token>` (port 443,
  a token of 20 to 128 letters, digits, `-` or `_`, no query but `product=live`, no fragment); anything else is dropped
  and that overlay is left out. The link goes only into a browser source's settings inside OBS's own scene collection,
  is never written to the plugin's settings file and never logged. Anyone with it can show the overlay; it can be
  reset in BluFox, and the plugin then puts the new link into its browser sources by itself.
- A chat overlay with `combinedChat: true` (it also shows YouTube chat) is never added to a scene: Twitch's Terms of
  Service forbid other platforms' chat on the Twitch stream.
- A `version` the plugin has not applied shows "New layout from BluFox" in the dock; nothing changes until **Apply**,
  and Apply only touches the scenes the builder made, keeping whatever the streamer moved, resized or removed in OBS.
- `403 {"error":"insufficient_scope"}`: the connection is older than the scene builder; it offers to connect again and
  builds the scenes without overlays meanwhile.
- The vertical picture (`vertical.on`, `scenes[].vertical`; older servers send neither, and the picture stays off):
  per scene the overlays in their places in a 1080 × 1920 frame (`items[]` with a `url` of
  `…/o/<token>?scene=<id>&format=vertical`, the only query fields allowed being `product`, `scene` and `format`),
  up to two `cameras` (box, and `crop` in % of the camera's picture, or `null` for the middle) and a `layersUrl`
  (`…/o/layers/<workspace>/<signature>?scene=<id>&format=vertical`). Links that are not exactly that are dropped, as
  above. When `on` is true and the streamer applies the layout (or builds the scenes), the plugin makes one vertical
  scene per builder scene: the game picture cropped to the middle, the camera with its crop, each overlay as a muted
  full-frame 1080 × 1920 browser source (sounds stay with the landscape pages), the layers page on top; a combined chat
  is left out (the vertical picture can go to Twitch). The vertical picture follows the program scene.
  - OBS 31.1 and newer: an OBS canvas "BluFox vertical" (libobs canvas API). OBS's Enhanced Broadcasting can send it to
    Twitch as the additional canvas (OBS 32 or newer, set in OBS's own stream settings), and a BluFox destination
    (TikTok, YouTube or a custom server with its own stream key) can stream it.
  - OBS 30.0 to 31.0: private scenes rendered by a 1080 × 1920 view with its own video output, offered to BluFox
    destinations as the canvas "BluFox vertical" (not saved in the scene collection, not visible to the rest of OBS).
  - Older: not available. Turning the picture on or off counts as a change in "New layout from BluFox".

Errors from the action routes are shown in plain language: `409 not_live` → "Works while you are live",
`409 twitch` / `502` → "Twitch isn't answering", other `409` → "Twitch isn't set up for this in BluFox yet",
`403` → "Your role on this channel doesn't allow this", `429` → "Too many at once".

### The internet check (`speedtest/*`)

When you are connected, the setup's internet check uploads to BluFox's own server, so it works for everyone (also
YouTube-only or Kick, without a Twitch key). The plugin sends random bytes (they compress to nothing, and they say
nothing about you) in requests of half a second of data each (at most `chunkBytes`, 4 MiB), three at a time, paced
like a stream: it starts at what your platforms need together and steps up by half every 3 seconds while the line
keeps up, to at most 50 Mbit/s, stopping at the first step the line can't carry. The server counts how fast the data
arrives and throws it away at once; it is never stored. At the end, `finish` answers what arrived per step, timed by
the server, and the plugin never reports more than that. The server allows 6 checks per connection and hour, one at a
time, at most 200 MiB and 40 seconds each. Only while nothing is live; a stream that starts ends the check at once.
When the plugin is not connected, or BluFox's server can't be reached, it uses Twitch's bandwidth test instead (below);
never both at once.

## Other destinations

- **Profile picture:** `https://static-cdn.jtvnw.net/…` only, see above.
- **Upload test with Twitch (setup, only when you click it, and only when the plugin isn't connected to BluFox or
  BluFox's server can't be reached):** an RTMP(S) test stream of up to 26 seconds to your own Twitch ingest
  server (`*.twitch.tv` or `*.contribute.live-video.net` only), with your Twitch stream key plus `?bandwidthtest=true`
  (Twitch's bandwidth test mode, not shown on your channel). Its bitrate steps up from what your platforms need to at
  most 50 Mbit/s and stops at the first step your line can't carry cleanly. Only while nothing is live. No speed test
  service, nothing to BluFox. See [SECURITY.md](../SECURITY.md).

## What the plugin never sends to BluFox

Stream keys, ingest servers, the list or settings of your outputs, video, audio, your PC's name or your OS user name.
Stream keys go only to each platform's own ingest server, through OBS's RTMP output.

## Updates (GitHub, not BluFox)

Once a day, if enabled in Settings: `GET https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases?per_page=10`
with its own allowlist that contains only `api.github.com`. Only `tag_name`, `prerelease` and `draft` are read. The
newest valid version tag (`v1.2.3`, `v1.2.3-beta.1`) that is newer than the running version is offered; pre-releases
only with *Beta versions* on. The release page link is built by the plugin from the tag.

On Windows, *Update to vX.Y.Z* then reads `GET https://api.github.com/repos/D-Arox/BluFox_Live_OBS/releases/tags/<tag>`
(asset names and the release notes), downloads `SHA256SUMS.txt` and `BluFox-Live-OBS-windows-x64-setup.exe` from
`https://github.com/D-Arox/BluFox_Live_OBS/releases/download/<tag>/` (one redirect to `objects.githubusercontent.com`
allowed), and runs the setup only if its SHA-256 matches. See SECURITY.md.
