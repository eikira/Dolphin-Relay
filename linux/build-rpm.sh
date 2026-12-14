#!/bin/bash
# Usage: build-rpm.sh <dolphin-relay binary> <Sys folder> <version> <output folder> <dist-tag>
# Example dist-tag: fedora or el9
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4 dist_tag=$5
arch=$(uname -m)
topdir=$(mktemp -d)
trap 'rm -rf "$topdir"' EXIT

mkdir -p "$topdir/BUILD" "$topdir/RPMS" "$topdir/SOURCES" "$topdir/SPECS" "$topdir/SRPMS"
bash "$here/stage.sh" "$topdir/STAGE" "$binary" "$sys"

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
[ "\$1" = 0 ] || exit 0
if [ -f /etc/systemd/system/dolphin-relay.service ]; then
  systemctl stop dolphin-relay.service 2>/dev/null || true
fi
/opt/dolphin-relay/stop-relay.sh dolphin

%post
/opt/dolphin-relay/user-setup.sh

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
