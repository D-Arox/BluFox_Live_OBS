# Releasing (for the owner)

Releases are built and published by [`.github/workflows/release.yml`](../.github/workflows/release.yml) when a tag
`v<version>` is pushed. The tag must match `version` in `buildspec.json` (for example `0.2.0` → `v0.2.0`).

Until SignPath is set up, the workflow still runs: it skips signing, publishes the Windows installer with
`-UNSIGNED` in its name and prints a notice in the run summary.

## One-time setup: code signing with SignPath Foundation

1. **Apply** at [signpath.org](https://signpath.org) for the free open-source program. Link this repository and
   [CODE_SIGNING.md](../CODE_SIGNING.md). The project must be public, OSI-licensed (GPL-2.0) and released already
   or about to be.
2. **After approval**, in the SignPath web app:
   - create the **project** (note its slug, for example `blufox-live-obs`);
   - add the GitHub repository as a **trusted build system** for the project;
   - create an **artifact configuration** for an Inno Setup `.exe` (PE file inside a ZIP artifact, since GitHub
     artifacts are ZIP files);
   - create the **signing policy** `release-signing` with yourself as approver.
3. **Install the SignPath GitHub App** on this repository (SignPath shows the link during setup), so SignPath can
   verify that an artifact really came from this repository's workflow.
4. **Repository settings → Secrets and variables → Actions**:
   - variables: `SIGNPATH_ORGANIZATION_ID` (from SignPath → Organization), `SIGNPATH_PROJECT_SLUG`,
     `SIGNPATH_SIGNING_POLICY_SLUG` = `release-signing`;
   - secret: `SIGNPATH_API_TOKEN` (a SignPath API token of a CI user with submitter rights on the project).
5. **Turn on MFA** for your GitHub account and your SignPath account (required by SignPath Foundation for every team
   member).

## Each release

1. Update `version` in `buildspec.json`, merge to `main`.
2. `git tag v0.2.0 && git push origin v0.2.0`
3. Watch the **Release** workflow. With SignPath set up, approve the signing request in SignPath when it appears
   (`wait-for-completion` waits up to 10 minutes).
4. Check the GitHub Release: installers for Windows (signed or `-UNSIGNED`), macOS (`.pkg`), Linux (`.deb` and
   `.tar.xz`), and the checksums in the notes.

Every release carries `SHA256SUMS.txt` (sha256sum format) and the same list in its notes. The Windows self-update
refuses a setup without a matching checksum, so never edit release assets by hand after publishing; publish a new
version instead. The plugin's update check picks up the new release within a day (betas only for people with *Beta
versions* on). The installer is built with Inno Setup 6.7.4, pinned and hash-checked in
`.github/actions/setup-inno`.
