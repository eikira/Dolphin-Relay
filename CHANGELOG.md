# Changes

## 0.4.1
- Web control page: list all active 6-hour download links with remaining time, copy, and manual delete
- Web control page: configurable download speed limit (1–10 MB/s, hard-capped at 10 MB/s)
- Fix flaky multi-client save-sync race in automated tests (`relay-test`)

## 0.4
- Web control users: one administrator, plus users who can do everything except manage users
- Lock-out after wrong passwords; the log and chat say who did what
- The package now brings `pkexec`
- After updating from 0.3 run `setup-web.sh` once

## 0.3
- Web control page: run the relay without a window and control it from a browser
- `setup-web.sh`: HTTPS and password with Caddy

## 0.2
- Copy IP button
- Click the empty part of the game list to unselect
- Windows version and installer; Debian `.deb` package
- Debian package: no launcher warning, no colour manager password popup
- Releases built by a manually started GitHub workflow

## 0.1
- First Debian 13 version
- Fix: Wii saves can be imported on a relay that never ran the game
