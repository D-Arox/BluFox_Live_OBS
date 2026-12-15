# Code signing policy

Free code signing provided by SignPath.io, certificate by SignPath Foundation.

Windows releases of BluFox Live for OBS are signed through the [SignPath Foundation](https://signpath.org) program for
open-source projects, under its [terms](https://signpath.org/terms). This page describes how this project meets them.

## Team and roles

| Role | Who |
|---|---|
| Project owner (committer and maintainer) | [D-Arox](https://github.com/D-Arox) (Arox) |
| Reviewers | D-Arox (Arox) |
| Approvers (approve each signing request) | D-Arox (Arox) |

For now one person holds all roles. When more people join, this table is updated before they get any role.

Every team member must use **multi-factor authentication** for both their **GitHub** account and their **SignPath**
account.

## What gets signed

- Only artifacts that **GitHub Actions builds from this public repository** are signed: the Windows installer
  produced by [`.github/workflows/release.yml`](.github/workflows/release.yml) from a `v*` tag, on GitHub-hosted
  runners. Nothing built on a personal computer is ever submitted for signing.
- Every signing request is approved manually by an approver.
- Only this project's own files are signed with this certificate. **Upstream libraries are not signed with it**: OBS
  Studio, Qt, libcurl and every other third-party binary keep their own signatures (or none) and are not re-signed.
  The installer contains only the plugin's own DLL and data files.

## Privacy

The plugin only talks to the streaming platforms you configure (to send your stream to their ingest servers) and,
when you are signed in to BluFox, to `*.blufox-studio.com`. If you leave the update check on, it reads the
release list from `api.github.com` once a day (and on Windows, when you choose to update, downloads the setup from
this repository's GitHub releases). There is **no analytics and no tracking**. See
[SECURITY.md](SECURITY.md) and [docs/API.md](docs/API.md) for exactly what is sent.
