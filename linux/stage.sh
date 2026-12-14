#!/bin/bash
# Lays out the installed files under <root>. Used by the .deb, the .rpm and the portable build.
# Usage: stage.sh <root> <dolphin-relay binary> <Sys folder>
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$1 binary=$2 sys=$3
app="$root/opt/dolphin-relay"

install -d "$app" "$root/usr/share/applications" "$root/etc/polkit-1/rules.d" \
  "$root/usr/share/doc/dolphin-relay"
install -m 755 "$binary" "$app/dolphin-relay"
strip "$app/dolphin-relay"
for script in start.sh toggle-mode.sh setup-web.sh stop-relay.sh user-setup.sh; do
  install -m 755 "$here/$script" "$app/$script"
done
install -m 644 "$here/dolphin-relay.service" "$app/dolphin-relay.service"
cp -r "$sys" "$app/Sys"
install -m 644 "$here/45-dolphin-relay-colord.rules" "$here/46-dolphin-relay-toggle.rules" \
  "$root/etc/polkit-1/rules.d/"
install -m 644 "$here/../LICENSE" "$root/usr/share/doc/dolphin-relay/copyright"
install -m 644 "$here/dolphin-relay.desktop" "$here/dolphin-relay-toggle.desktop" \
  "$root/usr/share/applications/"
