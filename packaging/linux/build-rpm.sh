#!/bin/bash
# Usage: build-rpm.sh <dolphin-relay binary> <Sys folder> <version> <output folder> <dist-tag>
# Example dist-tag: fedora or el9
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4 dist_tag=$5
arch=$(uname -m)
topdir=$(mktemp -d)
trap 'rm -rf "$topdir"' EXIT

mkdir -p "$topdir/BUILD" "$topdir/RPMS" "$topdir/SOURCES" "$topdir/SPECS" "$topdir/SRPMS" "$topdir/STAGE/opt/dolphin-relay" \
  "$topdir/STAGE/usr/share/applications" "$topdir/STAGE/etc/polkit-1/rules.d" "$topdir/STAGE/usr/share/doc/dolphin-relay"

install -m 755 "$binary" "$topdir/STAGE/opt/dolphin-relay/dolphin-relay"
strip "$topdir/STAGE/opt/dolphin-relay/dolphin-relay"
install -m 755 "$here/start.sh" "$topdir/STAGE/opt/dolphin-relay/start.sh"
install -m 755 "$here/toggle-mode.sh" "$topdir/STAGE/opt/dolphin-relay/toggle-mode.sh"
install -m 755 "$here/setup-web.sh" "$topdir/STAGE/opt/dolphin-relay/setup-web.sh"
install -m 644 "$here/dolphin-relay.service" "$topdir/STAGE/opt/dolphin-relay/dolphin-relay.service"
cp -r "$sys" "$topdir/STAGE/opt/dolphin-relay/Sys"
install -m 644 "$here/45-dolphin-relay-colord.rules" "$topdir/STAGE/etc/polkit-1/rules.d/"
install -m 644 "$here/46-dolphin-relay-toggle.rules" "$topdir/STAGE/etc/polkit-1/rules.d/"
install -m 644 "$here/../../LICENSE" "$topdir/STAGE/usr/share/doc/dolphin-relay/copyright"

cat > "$topdir/STAGE/usr/share/applications/dolphin-relay.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=Dolphin-Relay
Comment=Netplay room for Dolphin
Exec=/opt/dolphin-relay/start.sh
Icon=network-server
Terminal=false
Categories=Game;
END

cat > "$topdir/STAGE/usr/share/applications/dolphin-relay-toggle.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=Toggle Dolphin-Relay Mode
Comment=Switch between Web Control and the Desktop window
Exec=/opt/dolphin-relay/toggle-mode.sh
Icon=view-refresh
Terminal=false
Categories=Game;
END

cat > "$topdir/SPECS/dolphin-relay.spec" <<END
%global debug_package %{nil}
%global __brp_check_rpaths %{nil}

Name:           dolphin-relay
Version:        ${version}
Release:        1.${dist_tag}
Summary:        Netplay room for Dolphin without emulation
License:        GPL-2.0-or-later
URL:            https://dolphin-emu.org
Requires:       qt6-qtbase, qt6-qtbase-gui, libevdev, systemd-libs, libXi, libXrandr, libX11, libglvnd-egl, bzip2-libs, xdg-utils, polkit

%description
A netplay room for the Dolphin emulator that passes button presses between players without running emulation. Includes Web Control panel support.

%install
mkdir -p %{buildroot}
cp -a ${topdir}/STAGE/* %{buildroot}/

%preun
user=dolphin
if [ -f /etc/systemd/system/dolphin-relay.service ]; then
  systemctl stop dolphin-relay.service 2>/dev/null || true
fi
if id "\$user" >/dev/null 2>&1; then
  pkill -u "\$user" -f "^/bin/sh /opt/dolphin-relay/start.sh" 2>/dev/null || true
  pkill -u "\$user" -x dolphin-relay 2>/dev/null || true
fi

%post
user=dolphin
if id "\$user" > /dev/null 2>&1; then
  home=\$(getent passwd "\$user" | cut -d: -f6)
  entry=/usr/share/applications/dolphin-relay.desktop
  toggle_entry=/usr/share/applications/dolphin-relay-toggle.desktop
  for dir in "\$home/Files" "\$home/Desktop" "\$home/.config" "\$home/.config/autostart"; do
    [ -d "\$dir" ] || install -d -o "\$user" -g "\$user" "\$dir"
  done
  install -o "\$user" -g "\$user" -m 755 "\$entry" "\$home/Desktop/dolphin-relay.desktop"
  install -o "\$user" -g "\$user" -m 755 "\$toggle_entry" "\$home/Desktop/dolphin-relay-toggle.desktop"
  if [ -f /etc/systemd/system/dolphin-relay.service ]; then
    install -m 644 /opt/dolphin-relay/dolphin-relay.service /etc/systemd/system/dolphin-relay.service
    systemctl daemon-reload || true
    systemctl restart dolphin-relay.service || true
  else
    install -o "\$user" -g "\$user" -m 755 "\$entry" "\$home/.config/autostart/dolphin-relay.desktop"
  fi
fi

%files
/opt/dolphin-relay
/usr/share/applications/dolphin-relay.desktop
/usr/share/applications/dolphin-relay-toggle.desktop
/etc/polkit-1/rules.d/45-dolphin-relay-colord.rules
/etc/polkit-1/rules.d/46-dolphin-relay-toggle.rules
/usr/share/doc/dolphin-relay/copyright
END

rpmbuild --define "_topdir $topdir" -bb "$topdir/SPECS/dolphin-relay.spec"
mkdir -p "$out"
cp "$topdir/RPMS/$arch/"*.rpm "$out/"
