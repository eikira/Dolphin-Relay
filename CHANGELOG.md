# Changes

## 0.4.2
- Fixed `change_password` action placement in `relay/Main.cpp` (`Window::Action`)
- All `0.4.1` features and build fixes consolidated into clean `0.4.2` release

## 0.4.1
- Web control page: list all active 6-hour download links with remaining time, copy, and manual delete
- Web control page: configurable download speed limit (1–10 MB/s, hard-capped at 10 MB/s)
- Web control page: self-service **Change password** form and **Log out** button with signed-in user display
- Build & release workflow: restored macOS (Apple Silicon) bundle build and fixed multi-client save-sync race in `relay-test`
- Installer & packaging: incremental `0.4.x` versioning, clean in-place upgrades on Windows and Debian (`prerm`), and desktop mode toggle shortcut

## 0.4
- Web control page (`relay/web/`): browser access with HTTPS via Caddy, users with administrator and
  user roles, rate-limited login, and every control from the desktop window
- Large file uploads (up to 4 GB) directly into `~/Files`, file deletion, and 6-hour download links
  that work without a login, throttled to 10 MB/s
- `packaging/linux/setup-web.sh`: sets up the service, Caddy, firewall, and first administrator
- `tests/web_test.py`: automated test of the web interface
