#!/bin/bash
# Usage: build-deb.sh <dolphin-relay binary> <Sys folder> <version> <output folder> [distro-suffix]
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4 suffix=$5
arch=$(dpkg --print-architecture)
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

# Resolve bzip2 runtime package name across Debian 12/13 and Ubuntu 24.04/26.04
if dpkg-query -W -f='${Status}' libbz2-1.0 2>/dev/null | grep -q "install ok installed"; then
  bz2_dep="libbz2-1.0"
else
  bz2_dep="libbz2-1.0 | libbz2-1.0t64"
fi

# Resolve PolicyKit agent dependency across Debian/Ubuntu releases
if dpkg-query -W -f='${Status}' pkexec 2>/dev/null | grep -q "install ok installed"; then
  pkexec_dep="pkexec"
else
  pkexec_dep="pkexec | policykit-1"
fi

cat > "$root/DEBIAN/control" <<END
Package: dolphin-relay
Version: $version
Architecture: $arch
Maintainer: Dolphin-Relay <noreply@example.invalid>
Depends: libc6, libstdc++6, libqt6widgets6, qt6-qpa-plugins, libxcb-cursor0, libevdev2, libudev1, libxi6, libxrandr2, libx11-6, libegl1, $bz2_dep, xdg-utils, $pkexec_dep
Recommends: thunar, gvfs, libglib2.0-bin, dbus
Suggests: caddy
Section: games
Priority: optional
Description: Netplay room for Dolphin without emulation
END
install -m 755 "$here/prerm" "$root/DEBIAN/prerm"
install -m 755 "$here/postinst" "$root/DEBIAN/postinst"

mkdir -p "$out"
if [ -n "$suffix" ]; then
  pkg_name="dolphin-relay_${version}_${suffix}_${arch}.deb"
else
  pkg_name="dolphin-relay_${version}_${arch}.deb"
fi
dpkg-deb --root-owner-group --build "$root" "$out/$pkg_name"
