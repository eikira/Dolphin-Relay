# Notes for AI coding agents

Dolphin-Relay is a netplay room for the Dolphin emulator that runs no emulation. GPL-2.0-or-later.

## Layout
| Path | Content |
|---|---|
| `relay/RelayCore.*` | Room, games, saves, start/stop, buffer suggestion. No window |
| `relay/Main.cpp` | Window, settings, and everything the web page can do |
| `relay/Web.*`, `relay/Users.*`, `relay/web/` | Web server (127.0.0.1 only), logins, control page |
| `relay/Test.cpp`, `tests/` | End-to-end tests with made-up game files |
| `dolphin/` | Changed Dolphin files and the IDs of the originals |
| `prepare.py` | Downloads Dolphin and adds `relay/` and `dolphin/` to it |
| `linux/` | `.deb`, `.rpm`, portable package, service and web control scripts |
| `macos/`, `windows/` | App bundle script, installer script |
| `docs/` | Guides as HTML pages; every command block has a Copy button |

`linux/stage.sh` is the one list of installed Linux files; `linux/user-setup.sh` is the one
post-install step. Both are shared by all three Linux packages.

## Rules
- Do not build, create or change files before the maintainer says "go". Answer questions first.
- Players use the unmodified official Dolphin. The relay is built from the commit in
  `DOLPHIN_COMMIT` with its changes left uncommitted, or the version check fails.
- No full copy of Dolphin in the repository.
- Web control is Linux only. Its setup must never stop, restart or overwrite other Caddy sites.
- Workflows run only by hand, with every system unticked, and create draft releases. Build steps
  live in `release.yml`; `release-self-hosted.yml` only calls it. A new system goes into both.
- Keep `README.md`, `CHANGELOG.md`, the guides and this file current. Commands in user guides go
  into Copy containers.
- No personal data, keys, local paths or private setup in this repository.
- No build output, logs or test files in the repository.

How to build and release: `docs/BUILDING.html`.
