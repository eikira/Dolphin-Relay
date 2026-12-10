#!/bin/bash
# Web control for Dolphin-Relay. Run as root:
#   /opt/dolphin-relay/setup-web.sh          switch it on (or change address / password)
#   /opt/dolphin-relay/setup-web.sh off      back to the window on the remote desktop
set -e
user=dolphin
here=/opt/dolphin-relay
caddyfile=/etc/caddy/Caddyfile
marker="# Written by Dolphin-Relay setup-web.sh"

fail() { echo; echo "STOPPED: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || fail "run this as root (in PuTTY)."
id "$user" > /dev/null 2>&1 || fail "the user '$user' does not exist."
home=$(getent passwd "$user" | cut -d: -f6)
autostart="$home/.config/autostart/dolphin-relay.desktop"

stop_desktop_relay() {
  # The start script first, or it brings the relay straight back.
  pkill -u "$user" -f "^/bin/sh $here/start.sh$" 2> /dev/null || true
  pkill -u "$user" -x dolphin-relay 2> /dev/null || true
  sleep 1
}

if [ "$1" = off ]; then
  systemctl disable --now dolphin-relay.service 2> /dev/null || true
  rm -f /etc/systemd/system/dolphin-relay.service
  systemctl daemon-reload
  if grep -qs "$marker" "$caddyfile"; then
    systemctl disable --now caddy 2> /dev/null || true
  fi
  install -d -o "$user" -g "$user" "$home/.config" "$home/.config/autostart"
  install -o "$user" -g "$user" -m 755 /usr/share/applications/dolphin-relay.desktop "$autostart"
  echo "Web control is off. The relay starts with the remote desktop again."
  echo "Start it now with its desktop icon."
  exit 0
fi

echo "This puts a password protected control page for Dolphin-Relay on the internet."
echo
read -rp "Your domain name (for example myname.example.org): " domain
domain=${domain#https://}
domain=${domain#http://}
domain=${domain%/}
[[ "$domain" =~ ^[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?(\.[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?)+$ ]] ||
  fail "'$domain' is not a domain name."
resolved=$(getent ahostsv4 "$domain" | awk 'NR==1{print $1}')
[ -n "$resolved" ] || fail "'$domain' has no address yet. Check the spelling and the No-IP client."

read -rp "Your (administrator) user name [admin]: " login
login=${login:-admin}
[[ "$login" =~ ^[A-Za-z0-9_.-]+$ ]] || fail "use letters and digits only for the user name."
echo "Choose a password of at least 12 characters. Nothing shows while you type."
read -rsp "Password: " password; echo
read -rsp "Same password again: " again; echo
[ "$password" = "$again" ] || fail "the two passwords differ."
[ "${#password}" -ge 12 ] || fail "the password is shorter than 12 characters."

if ! command -v caddy > /dev/null || ! command -v curl > /dev/null; then
  if command -v apt-get > /dev/null; then
    apt-get update
    apt-get install -y caddy curl
  elif command -v dnf > /dev/null; then
    dnf install -y 'dnf-command(copr)' curl || dnf install -y dnf-plugins-core curl || true
    dnf copr enable -y @caddy/caddy || true
    dnf install -y caddy curl
  elif command -v pacman > /dev/null; then
    pacman -Sy --noconfirm caddy curl
  else
    fail "could not install caddy and curl automatically; install them manually first."
  fi
fi

public=$(curl -4 -fsS -m 8 -H "X-Is-Dolphin: 1" https://ip.dolphin-emu.org/ 2> /dev/null || true)
if [ -n "$public" ] && [ "$public" != "$resolved" ]; then
  echo "WARNING: $domain points to $resolved, but this server is $public."
  read -rp "Continue anyway? [y/N] " answer
  [ "$answer" = y ] || [ "$answer" = Y ] || fail "fix the domain first."
fi
if command -v ss > /dev/null && ss -Hltnp '( sport = :80 or sport = :443 )' | grep -v '"caddy"' | grep -q .; then
  ss -ltnp '( sport = :80 or sport = :443 )'
  fail "another program already uses port 80 or 443."
fi

# The relay checks the logins itself; it keeps only a salted hash of the password.
printf '%s\n' "$password" |
  runuser -u "$user" -- env HOME="$home" "$here/dolphin-relay" --set-admin "$login" ||
  fail "the login could not be saved."
unset password again

if [ -f "$caddyfile" ] && ! grep -q "$marker" "$caddyfile"; then
  cp "$caddyfile" "$caddyfile.before-dolphin-relay"
fi
cat > "$caddyfile" <<END
$marker
$domain {
	request_body {
		max_size 10GB
	}
	reverse_proxy 127.0.0.1:8080 {
		header_up Host 127.0.0.1:8080
	}
}
END
chown root:caddy "$caddyfile" 2> /dev/null || true
chmod 640 "$caddyfile"
caddy validate --config "$caddyfile" --adapter caddyfile > /dev/null 2>&1 ||
  fail "Caddy does not accept $caddyfile."

if command -v ufw > /dev/null && ufw status | grep -q "Status: active"; then
  ufw allow 80/tcp
  ufw allow 443/tcp
fi
if command -v firewall-cmd > /dev/null && systemctl is-active --quiet firewalld; then
  firewall-cmd --permanent --add-service=http
  firewall-cmd --permanent --add-service=https
  firewall-cmd --reload
fi

rm -f "$autostart"
stop_desktop_relay
install -d -o "$user" -g "$user" "$home/Files"
install -m 644 "$here/dolphin-relay.service" /etc/systemd/system/dolphin-relay.service
systemctl daemon-reload
systemctl enable dolphin-relay.service
systemctl restart dolphin-relay.service
systemctl enable caddy
systemctl restart caddy

# Without a password the relay answers 401, which shows that it is up.
answers() { [ "$(curl -s -m 2 -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/api/state)" = 401 ]; }
for _ in 1 2 3 4 5 6 7 8 9 10; do
  answers && break
  sleep 1
done
answers ||
  fail "the relay does not answer. See: journalctl -u dolphin-relay -n 30 --no-pager"

echo
echo "Done. Open   https://$domain   and log in as '$login'."
echo "The first time can take a minute, while the certificate is fetched."
echo "If the page does not load: journalctl -u caddy -n 30 --no-pager"
