#!/bin/bash
# Usage: build-deb.sh <dolphin-relay binary> <Sys folder> <version> <output folder> <distro label>
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4 label=$5
arch=$(dpkg --print-architecture)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
chmod 755 "$root"

bash "$here/stage.sh" "$root" "$binary" "$sys"
install -d "$root/DEBIAN"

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
dpkg-deb --root-owner-group --build "$root" "$out/dolphin-relay_${version}_${label}_${arch}.deb"
