#!/bin/sh
# Desktop icons, autostart and service for the user "dolphin" of the setup guide. Run as root
# after the files are in place: by the .deb, the .rpm and the portable install.sh.
set -e
user=dolphin
id "$user" > /dev/null 2>&1 || exit 0
home=$(getent passwd "$user" | cut -d: -f6)
entry=/usr/share/applications/dolphin-relay.desktop
toggle_entry=/usr/share/applications/dolphin-relay-toggle.desktop

for dir in "$home/Files" "$home/Desktop" "$home/.config" "$home/.config/autostart"; do
  [ -d "$dir" ] || install -d -o "$user" -g "$user" "$dir"
done
install -o "$user" -g "$user" -m 755 "$entry" "$home/Desktop/dolphin-relay.desktop"
install -o "$user" -g "$user" -m 755 "$toggle_entry" "$home/Desktop/dolphin-relay-toggle.desktop"

if [ -f /etc/systemd/system/dolphin-relay.service ]; then
  # Web control is on: the service runs the relay, so no autostart with the desktop.
  install -m 644 /opt/dolphin-relay/dolphin-relay.service /etc/systemd/system/dolphin-relay.service
  systemctl daemon-reload || true
  systemctl restart dolphin-relay.service || true
else
  install -o "$user" -g "$user" -m 755 "$entry" "$home/.config/autostart/dolphin-relay.desktop"
fi

# Mark the desktop icons as trusted, so XFCE does not warn about them.
for icon in "$home/Desktop/dolphin-relay.desktop" "$home/Desktop/dolphin-relay-toggle.desktop"; do
  sum=$(sha256sum "$icon" | cut -d' ' -f1)
  runuser -u "$user" -- env HOME="$home" dbus-run-session -- \
    gio set -t string "$icon" metadata::xfce-exe-checksum "$sum" > /dev/null 2>&1 || true
done
