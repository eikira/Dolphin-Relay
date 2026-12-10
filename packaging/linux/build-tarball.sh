#!/bin/bash
# Usage: build-tarball.sh <dolphin-relay binary> <Sys folder> <version> <output folder> <distro-label>
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4 label=$5
arch=$(uname -m)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

pkg_dir="dolphin-relay-${version}-${label}-${arch}"
root="$stage/$pkg_dir"
install -d "$root/opt/dolphin-relay" "$root/usr/share/applications" "$root/etc/polkit-1/rules.d" "$root/usr/share/doc/dolphin-relay"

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

cat > "$root/install.sh" <<'END'
#!/bin/bash
set -e
[ "$(id -u)" = 0 ] || { echo "Run as root: sudo ./install.sh" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
cp -a "$here/opt/dolphin-relay" /opt/
cp -a "$here/usr/share/applications/"*.desktop /usr/share/applications/
mkdir -p /etc/polkit-1/rules.d /usr/share/doc/dolphin-relay
cp -a "$here/etc/polkit-1/rules.d/"*.rules /etc/polkit-1/rules.d/
cp -a "$here/usr/share/doc/dolphin-relay/copyright" /usr/share/doc/dolphin-relay/
user=dolphin
if id "$user" >/dev/null 2>&1; then
  home=$(getent passwd "$user" | cut -d: -f6)
  for dir in "$home/Files" "$home/Desktop" "$home/.config" "$home/.config/autostart"; do
    [ -d "$dir" ] || install -d -o "$user" -g "$user" "$dir"
  done
  install -o "$user" -g "$user" -m 755 /usr/share/applications/dolphin-relay.desktop "$home/Desktop/dolphin-relay.desktop"
  install -o "$user" -g "$user" -m 755 /usr/share/applications/dolphin-relay-toggle.desktop "$home/Desktop/dolphin-relay-toggle.desktop"
  if [ -f /etc/systemd/system/dolphin-relay.service ]; then
    install -m 644 /opt/dolphin-relay/dolphin-relay.service /etc/systemd/system/dolphin-relay.service
    systemctl daemon-reload || true
    systemctl restart dolphin-relay.service || true
  else
    install -o "$user" -g "$user" -m 755 /usr/share/applications/dolphin-relay.desktop "$home/.config/autostart/dolphin-relay.desktop"
  fi
fi
echo "Installed Dolphin-Relay to /opt/dolphin-relay."
echo "Run  sudo /opt/dolphin-relay/setup-web.sh  to enable Web Control."
END
chmod 755 "$root/install.sh"

mkdir -p "$out"
tar -C "$stage" -czf "$out/${pkg_dir}.tar.gz" "$pkg_dir"
