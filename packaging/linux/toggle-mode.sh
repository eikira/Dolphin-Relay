#!/bin/bash
# Switches Dolphin-Relay between Web Control (background service) and the Desktop window.
here=/opt/dolphin-relay

notify() {
  if command -v zenity >/dev/null 2>&1; then
    zenity --info --title="Dolphin-Relay" --text="$1" --no-wrap >/dev/null 2>&1 &
  elif command -v notify-send >/dev/null 2>&1; then
    notify-send "Dolphin-Relay" "$1" >/dev/null 2>&1 || true
  fi
}

if systemctl is-active --quiet dolphin-relay.service; then
  # Web Control is active -> stop background services and open the desktop window
  systemctl stop dolphin-relay.service caddy.service 2>/dev/null || true
  pkill -u "$USER" -f "^/bin/sh $here/start.sh" 2>/dev/null || true
  pkill -u "$USER" -x dolphin-relay 2>/dev/null || true
  sleep 0.5
  nohup "$here/start.sh" >/dev/null 2>&1 &
  notify "Switched to Desktop Panel mode."
else
  # Desktop mode is active -> close desktop window and start Web Control services
  if [ ! -f /etc/systemd/system/dolphin-relay.service ]; then
    notify "Web Control is not configured yet.\nRun /opt/dolphin-relay/setup-web.sh once as root first."
    exit 1
  fi
  pkill -u "$USER" -f "^/bin/sh $here/start.sh" 2>/dev/null || true
  pkill -u "$USER" -x dolphin-relay 2>/dev/null || true
  sleep 0.5
  systemctl start dolphin-relay.service caddy.service
  notify "Switched to Web Control mode."
fi
