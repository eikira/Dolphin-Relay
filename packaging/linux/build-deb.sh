#!/bin/bash
# Usage: build-deb.sh <dolphin-relay binary> <Sys folder> <version> <output folder>
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
chmod 755 "$root"

install -d "$root/DEBIAN" "$root/opt/dolphin-relay" "$root/usr/share/applications" \
  "$root/etc/polkit-1/rules.d" "$root/usr/share/doc/dolphin-relay"
install -m 755 "$binary" "$root/opt/dolphin-relay/dolphin-relay"
strip "$root/opt/dolphin-relay/dolphin-relay"
install -m 755 "$here/start.sh" "$root/opt/dolphin-relay/start.sh"
install -m 755 "$here/toggle-mode.sh" "$root/opt/dolphin-relay/toggle-mode.sh"
install -m 755 "$here/setup-web.sh" "$root/opt/dolphin-relay/setup-web.sh"
install -m 644 "$here/dolphin-relay.service" "$root/opt/dolphin-relay/dolphin-relay.service"
cp -r "$sys" "$root/opt/dolphin-relay/Sys"
install -m 644 "$here/45-dolphin-relay-colord.rules" "$root/etc/polkit-1/rules.d/"
install -m 644 "$here/46-dolphin-relay-toggle.rules" "$root/etc/polkit-1/rules.d/"
install -m 644 "$here/../../LICENSE" "$root/usr/share/doc/dolphin-relay/copyright"

cat > "$root/usr/share/applications/dolphin-relay.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=Dolphin-Relay
Comment=Netplay room for Dolphin
Exec=/opt/dolphin-relay/start.sh
Icon=network-server
Terminal=false
Categories=Game;
END

cat > "$root/usr/share/applications/dolphin-relay-toggle.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=Toggle Dolphin-Relay Mode
Comment=Switch between Web Control and the Desktop window
Exec=/opt/dolphin-relay/toggle-mode.sh
Icon=view-refresh
Terminal=false
Categories=Game;
END

cat > "$root/DEBIAN/control" <<END
Package: dolphin-relay
Version: $version
Architecture: amd64
Maintainer: Dolphin-Relay <noreply@example.invalid>
Depends: libc6 (>= 2.38), libstdc++6, libqt6widgets6, qt6-qpa-plugins, libxcb-cursor0, libevdev2, libudev1, libxi6, libxrandr2, libx11-6, libegl1, libbz2-1.0, xdg-utils, pkexec
Recommends: thunar, gvfs, libglib2.0-bin, dbus
Suggests: caddy
Section: games
Priority: optional
Description: Netplay room for Dolphin without emulation
END
install -m 755 "$here/prerm" "$root/DEBIAN/prerm"
install -m 755 "$here/postinst" "$root/DEBIAN/postinst"

mkdir -p "$out"
dpkg-deb --root-owner-group --build "$root" "$out/dolphin-relay_${version}_amd64.deb"
