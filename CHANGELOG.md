# Changes

## 0.4.4
- Fixed `linux-el9` (Rocky Linux 9 / AlmaLinux 9 / RHEL 9) build by installing and enabling `gcc-toolset-13` (Dolphin requires GCC 12+)
- Fixed `linux-generic-tarball` build by using `debian:bookworm` (CMake 3.25 + glibc 2.36) instead of Ubuntu 22.04 (which only had CMake 3.22.1)
- Removed the duplicate unlabeled `dolphin-relay_<version>_amd64.deb` artifact from the Debian 13 job so only `dolphin-relay_<version>_debian13_amd64.deb` is uploaded

## 0.4.3
- Added extra Linux builds with Web Control and mode toggle (`setup-web.sh` + `toggle-mode.sh`) while keeping existing Windows, Debian 13, and macOS workflows intact:
  - Debian 12 (`dolphin-relay_0.4.3_debian12_amd64.deb`)
  - Debian 13 (`dolphin-relay_0.4.3_debian13_amd64.deb` and `dolphin-relay_0.4.3_amd64.deb`)
  - Debian 13 ARM64 (`dolphin-relay_0.4.3_debian13_arm64.deb`)
  - Ubuntu 24.04 LTS (`dolphin-relay_0.4.3_ubuntu24.04_amd64.deb`)
  - Ubuntu 26.04 LTS (`dolphin-relay_0.4.3_ubuntu26.04_amd64.deb`)
  - Fedora RPM (`dolphin-relay-0.4.3-1.fedora.x86_64.rpm`)
  - Rocky Linux 9 / AlmaLinux 9 / RHEL 9 RPM (`dolphin-relay-0.4.3-1.el9.x86_64.rpm`)
  - Generic portable Linux bundle (`dolphin-relay-0.4.3-linux-x86_64.tar.gz`)
- Updated `setup-web.sh` to support `apt-get`, `dnf` (Fedora & EL9 EPEL/COPR Caddy), and `pacman` (Arch), plus both `ufw` and `firewalld`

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
