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
| `GET categories?q=<2–100 characters>` | `channel:read` | nothing | `{"results":[{"id","name","boxArtUrl","viewers"}]}` | typing in the stream info's category search (250 ms after the last key) |
| `POST channel/info` | `channel:title` | `{"title"?,"categoryId"?,"tags"?,"platforms":["twitch",…]}` (only what changed) | `{"ok","results":{"twitch":"ok"\|code,"youtube":"not_supported",…}}` | "Update on Twitch" in stream info |
| `GET chat/settings` | `channel:read` | nothing | `{"followersOnly","followersOnlyMinutes","emoteOnly"}` | the chat window opens, a raid card shows, every 10 s while live with Emote-only on the quick actions |
| `PUT chat/settings` | `chat:moderate` | `{"followersOnly":…}` or `{"emoteOnly":…}` | as GET | the chat window's switches, the raid card's Followers-only, the Emote-only action |
| `POST chat/send` | `chat:send` | `{"text":"…","platform":"twitch"}` (1–500 characters) | `{"ok","messageId"}` | sending from the chat window |
| `POST chat/moderate` | `chat:moderate` | `{"platform":"twitch","action":"delete"\|"timeout"\|"ban","messageId":"…","seconds"?:600}` | `202 {"ok":true,"queued":true}` | Delete / Time out / Ban on a chat window line |
| `POST highlights/discord` | `controls` | `{"moments":[{"kind","at","title"}]}` (1–20) | `{"ok","channelId","messageUrl"}` | "Post highlights to Discord" after the stream |
| `GET stream/recap` | `channel:read` | nothing | the last stream's numbers (below) | 5 s and 60 s after the stream ends |
| `GET polls` / `GET giveaway` | `channel:read` | nothing | the running poll / prediction, the running giveaway | every 10 s while live, when Start poll, Prediction or Giveaway is on the quick actions |
| `POST polls`, `PATCH polls/<id>` | `engage` | `{"title","choices","duration"}`, `{"action":"end"}` | `{"ok","poll"}` | Start poll (again: end it) |
| `POST predictions`, `PATCH predictions/<id>` | `engage` | `{"title","outcomes","window"}`, `{"action":"lock"\|"resolve"\|"cancel","winningOutcomeId"?}` | `{"ok","prediction"}` | Prediction: start, lock, then pick the winner or cancel |
| `POST giveaway/start`, `giveaway/draw`, `giveaway/end` | `engage` | `{"prize","keyword","minutes","winners","who"}`, `{"count"}`, nothing | `202 {"ok":true,"queued":true}` | Giveaway: start, then draw or end |
| `POST overlays/<id>/goal/add` | `engage` | `{"amount":1}` | `{"ok","goal":{"current","target"}}` | Goal +1 |
| `POST songs/skip` | `engage` | nothing | `{"ok","nowPlaying"}` | Skip song |
| `PUT shield` | `controls` | `{"active":true\|false}` | `{"active","lastActivatedAt"}` | Shield mode |
| `POST raid` / `DELETE raid` | `controls` | `{"login":"…"}` / nothing | `{"ok":true}` | Raid (again within 90 s: cancel) |
| `POST speedtest/start` | – | no body | `200 {"testId","maxSeconds","maxBytes","chunkBytes","ceilingKbps"}` | the setup's internet check, when you start it |
| `POST speedtest/<testId>/chunk?step=<n>` | – | random test data (`application/octet-stream`) | `200 {"bytes","ms"}` | during that check only |
| `POST speedtest/<testId>/finish` | – | no body | `200 {"steps":[{"step","kbps",…}],"totalBytes"}` | at its end |
| `POST token/revoke` | – | `{}` with the token as Bearer | always `200` | "Disconnect" in Settings |

`GET channel` fields the dock uses: `channel.displayName` (or `channel.login`), `live`, `startedAt`, `title`,
`viewers`, `chatPerMinute`, `nextAdAt`, `momentsToday`, `lastRaid.{at,viewers,from}`, `can.{title,clip,marker}`, and,
when BluFox sends them, `category.{id,name,boxArtUrl}` and `tags[]`. The box art (Twitch's `box_art_url` template) is
loaded like the profile picture: only from `https://static-cdn.jtvnw.net/…`, without the token, PNG or JPEG, at most
512 KiB. It is kept in memory and as a PNG under the plugin's settings folder (`boxart/`, named by a hash of its link).
`null` means unknown and is shown as "—", never as 0. `lastRaid.from` is the raiding channel's login when BluFox's
raid history has the raid, otherwise `null` and the dock shows "Raid (38 viewers)". Buttons whose `can.*` is `false`
are hidden or disabled.

`channel.profileImageUrl` is loaded only when it is `https://static-cdn.jtvnw.net/…` (port 443), through a separate
image allowlist that contains only that host: a plain GET with `Accept: image/png, image/jpeg`, **without** the
`Authorization` header (the HTTP client refuses to send the token to any host but `*.blufox-studio.com`). At most
512 KiB; the `Content-Type` must be `image/png` or `image/jpeg` and match the file's first bytes; at most
1024×1024 pixels. When it is `null` or anything fails, the dock shows the first letter of `displayName`.

### Alert queue (`alerts/*`) and dock actions

The contract is BluFox's (`packages/shared/src/live-alert-queue.ts`). The plugin reads `rev`, `serverNow`, `paused`,
`brb`, `obsOpen`, `now`, `next[]`, `waiting` and `played[]`; of each entry `qid`, `eventId`, `kind`, `platform`,
`user.{login,name}`, `label`, `detail.{tier,months,viewers,bits,amount,amountText,reward,game,raidsBefore,lastRaidAt}`, `message`,
`durationMs`, `enqueuedAt`, `startedAt`, `endedAt`, `etaMs`, `test`, `replay`. Strings are length-capped, at most 60
entries per list are kept, and nothing of it is written to disk or the log. The progress of what is playing is
corrected for the clock difference with `serverNow`. `403 {"error":"insufficient_scope"}` (a connection made before
the queue existed) shows "Connect BluFox again" and stops polling; other `403`s hide the queue; network errors, `404`,
`429` and `5xx` are retried, slower each time. Errors of the action routes are shown in plain language as below
(`409 no_alerts`, `409 chat_connect`, `409 missing_scope` included).

### Dock routes (stream info, chat window, quick actions, after the stream)

The bodies are built and the answers read in [`src/net/dock_routes.cpp`](../src/net/dock_routes.cpp) (unit tested in
`tests/test_dock_routes.cpp`): texts are cut to Twitch's and BluFox's limits before sending (title 140, tags 10 of 25
letters and digits, chat 500, poll title 60 with 2–5 choices of 25, prediction title 45 with 2–10 outcomes, giveaway
prize 80 and keyword 50, highlight titles 140), ids are checked, and answers are read strictly.

- **Stream info.** The category search's `boxArtUrl` is kept only when it is Twitch's `{width}x{height}` template on
  `https://static-cdn.jtvnw.net/`; `viewers` is shown only when it isn't `null` (BluFox sends `null` today). "Update on
  Twitch" sends only what changed and the platforms that can take it: Twitch, plus YouTube or Kick if BluFox ever
  answers anything but `not_supported` for them. Today it answers `not_supported` for both, so the dock shows them as
  "not possible" (never as a switch) and says to change them on the platform. After the answer it asks `GET channel`
  again, so the header shows the new title, category and box art.
- **Chat window.** Sending is as the person's own Twitch account (`409 chat_connect` until they allow it on the Live
  page). YouTube can't be written to from BluFox, so the YouTube view says so instead of offering a box. Delete,
  time out (10 minutes) and ban are done by the BluFox bot (`202`); the window says it works when the bot is a
  moderator, and when a deleted line is still there 15 seconds later it asks to make the bot a moderator. `409
  chat_off`, `400 self` and `404 not_found` are said in plain words. The switches show Twitch's chat modes only once
  `GET chat/settings` answered; `409 missing_scope` asks to connect Twitch again on the BluFox website.
- **Raid card.** `detail.raidsBefore` / `detail.lastRaidAt` give "Raided you once before, in October." The raider's game
  gets its box art from the category search, found by its name. Followers-only shows and switches Twitch's mode.
- **After the stream.** `GET stream/recap` replaces the dock's own count when its `startedAt` is within ten minutes of
  the stream the dock saw; `tips: null` hides the tips tile instead of showing 0. "Post highlights to Discord" sends
  the markers, clips and raids of the stream; `409 no_discord`, `409 no_channel` and `discord` are said in plain words.
- **Quick actions.** Start poll, Prediction and Giveaway start with the settings made in Edit quick actions (without
  them, the editor opens on that action); pressed again they end the poll, lock the prediction and then offer its
  outcomes, or offer to draw or end the giveaway. Skip song answers `409 songs_off` while song requests are off on
  BluFox: the dock says so and stops offering it. Goal +1 adds to the goal overlay picked in the editor (the list comes
  from `GET layout`; only ids and names are kept, never the overlay links).
- **Scopes.** `chat:moderate` and `engage` are newer than many connections. Such a connection gets `403
  insufficient_scope` on those routes only: the dock then says "Connect BluFox again to use this" for that action, and
  everything else keeps working.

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
  `overlays[]` (`id`, `kind`, `name`, `enabled`, `url`, `combinedChat`). The plugin names `alerts`, `goal`, `chat`,
  `events` and `leaderboard` itself; any other kind of lower-case letters (the overlay pack's and Live 3.0's) is kept
  as "Overlay" with its BluFox name, since its page draws itself. Bad kinds and ids (`[A-Za-z0-9_-]{1,40}`), repeated
  ids and everything past 50 overlays are dropped; names are cut to 64 characters without control characters.
- The scenes as the Studio arranged them (`scenes[]`; servers before the overlay pack send none, and the templates'
  own places are used): per scene `items[]` (box `x`/`y`/`width`/`height`, `rotation`, `opacity`, `hidden`, `z`, and a
  `url` of `…/o/<token>?scene=<id>` for exactly that scene, the only query fields allowed being `product` and
  `scene`), up to two `cameras` (boxes in the 1920 × 1080 frame), the `transition` (`cut`, or `fade` with `ms`) and a
  `layersUrl` (`…/o/layers/<workspace>/<signature>?scene=<id>`). For each of the five template scenes BluFox sends,
  Build and Apply place exactly what the Studio shows: the template's background, game and text, the camera in each
  camera box (filled with the middle of the camera's picture, cropped to the box's shape), every overlay of the scene
  bottom to top as a full-frame 1920 × 1080 browser source at 0,0 with that scene's link, hidden where it is
  hidden in the Studio, and the layers page on top. The page draws the box at its place, size, rotation and opacity,
  so OBS applies none of them again (no crop, no offset, no turn).
  Starting soon, Be right back and Ending also carry `screen` (`placed`, `overlay` or `look`): BluFox draws the
  screen in the channel's look, exactly as the Studio shows it, so the builder adds no background or text of its own
  (and takes out the ones an earlier build added). `overlay`: the channel's screens overlay is the first item;
  `look`: `screenUrl` (`…/o/screen/<workspace>/<signature>?scene=<id>`, the layers page's rules) is placed under
  every other source. Without links, or with a `screenUrl` that is not exactly that, the template's own background
  and text stay. Each scene's transition goes into OBS's own
  "Transition Override" of that scene, unless the streamer set a different one in OBS. The streamer's own scenes
  (`template: null`) are not built.
- Every BluFox page (overlay, layers, screen) is a browser source exactly the size of OBS's base canvas (2560 × 1440
  on a 1440p canvas; 1080 × 1920 in the vertical picture), so OBS never scales it: the page lays out its
  1920 × 1080 picture and draws it at that size. Its frame rate is the canvas's ("Use custom frame rate" off), and
  it keeps running while hidden ("Shutdown source when not visible" and "Refresh browser when scene becomes active"
  off), so a scene switch never reloads it. Apply brings sources from earlier builds to that size and those
  settings. A crop given in page pixels (the templates' chat above the camera) is scaled to the page's size.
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
  full-frame 1080 × 1920 browser source (sounds stay with the landscape pages), the layers page on top, and for
  `screen: look` the vertical `screenUrl` (`…&format=vertical`) at the bottom; a combined chat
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
