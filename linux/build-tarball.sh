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
bash "$here/stage.sh" "$root" "$binary" "$sys"

cat > "$root/install.sh" <<'END'
#!/bin/bash
set -e
[ "$(id -u)" = 0 ] || { echo "Run as root: sudo ./install.sh" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
# An update cannot overwrite a program that is running.
if [ -f /etc/systemd/system/dolphin-relay.service ]; then
  systemctl stop dolphin-relay.service 2>/dev/null || true
fi
"$here/opt/dolphin-relay/stop-relay.sh" dolphin
cp -a "$here/opt/dolphin-relay" /opt/
cp -a "$here/usr/share/applications/"*.desktop /usr/share/applications/
mkdir -p /etc/polkit-1/rules.d /usr/share/doc/dolphin-relay
cp -a "$here/etc/polkit-1/rules.d/"*.rules /etc/polkit-1/rules.d/
cp -a "$here/usr/share/doc/dolphin-relay/copyright" /usr/share/doc/dolphin-relay/
/opt/dolphin-relay/user-setup.sh
echo "Installed Dolphin-Relay to /opt/dolphin-relay."
echo "Run  sudo /opt/dolphin-relay/setup-web.sh  to enable Web Control."
END
chmod 755 "$root/install.sh"

mkdir -p "$out"
tar -C "$stage" -czf "$out/${pkg_dir}.tar.gz" "$pkg_dir"
