# Contributing

Thanks for helping. Bug reports, translations and pull requests are welcome.

## Reporting bugs

Open an issue with your OS, OBS version, plugin version and what you expected. Attach the OBS log
(**Help → Log Files → Upload Current Log File**). The plugin never logs stream keys or tokens; please check before
you paste anything that it doesn't contain one.

Security problems go through private reporting, not issues: see [SECURITY.md](SECURITY.md).

## Building

See the README. Pure logic lives in `src/core/` (no OBS, no Qt) and has unit tests in `tests/`:

```sh
cmake -S tests -B build_tests && cmake --build build_tests && ctest --test-dir build_tests --output-on-failure
```

## Code style

- C++17. Formatting with **clang-format 19.1.1** (`.clang-format`) and CMake with **gersemi** (`.gersemirc`).
  CI checks both: `./build-aux/run-clang-format` and `./build-aux/run-gersemi`.
- Every visible string goes through OBS's locale system: add the key to `data/locale/en-US.ini` **and**
  `data/locale/de-DE.ini` (other languages are welcome).
- UI: native Qt widgets, no global style sheets. The dock, its chat window and its mini bar are a branded panel with
  the BluFox Live look: every colour, size and font of it comes from `src/core/brand.hpp` and the dock style sheet in
  `src/ui/theme.cpp` (the BluFox dashboard's tokens), never from the OBS theme. Setup, Settings and the scene builder
  follow the active OBS theme, with the ember accent `#ff6a3d` only for the logo and the primary button. Every control
  needs an accessible name, a tooltip, keyboard access and a visible focus ring. Status is never shown by colour alone.
- Never block OBS's UI thread: network calls go through `HttpClient`, credential store calls through
  `secrets::Worker`. libobs signals arrive on other threads; move to the Qt thread before touching state.
- Don't call the OBS frontend API before `OBS_FRONTEND_EVENT_FINISHED_LOADING`.

## Security rules for changes

- Secrets (stream keys, the BluFox token) live only in the OS credential store. Never write them to a file or a log,
  never send them anywhere but the platform's ingest (keys) or the BluFox API (token).
- New network destinations need a strong reason, an allowlist entry, a test in `tests/test_allowlist.cpp` and an update
  to `SECURITY.md` and `docs/API.md`.
- The plugin never downloads or runs code, with one exception: the Windows self-update (`src/net/updater.cpp`), which
  only runs a setup from this repository's GitHub releases whose SHA-256 matches the published checksums.
- Workflows: GitHub-hosted runners only (never self-hosted: this repository is public), `pull_request` (never
  `pull_request_target`), minimal `permissions`, third-party actions pinned to a full commit SHA.

## Pull requests

Keep them focused, describe what you tested (OS, OBS version), and add tests for logic in `src/core/`. By
contributing you agree that your work is licensed under GPL-2.0-or-later.
