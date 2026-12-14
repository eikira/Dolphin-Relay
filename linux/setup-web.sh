#!/bin/bash
# Web control for Dolphin-Relay. Run as root:
#   /opt/dolphin-relay/setup-web.sh          switch it on (or change address / port / password)
#   /opt/dolphin-relay/setup-web.sh off      back to the window on the remote desktop
#
# Other sites on the same Caddy are left alone: the relay's site has its own file, and the main
# Caddyfile only gets one import line.
set -e
user=dolphin
here=/opt/dolphin-relay
caddyfile=/etc/caddy/Caddyfile
sitefile=/etc/caddy/dolphin-relay.caddy
envfile=/etc/dolphin-relay.env
service=/etc/systemd/system/dolphin-relay.service
note="# Dolphin-Relay web control"
import_line="import $sitefile"
# First line of a Caddyfile written by earlier versions of this script.
old_marker="# Written by Dolphin-Relay setup-web.sh"

fail() { echo; echo "STOPPED: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || fail "run this as root (in PuTTY)."
id "$user" > /dev/null 2>&1 || fail "the user '$user' does not exist."
home=$(getent passwd "$user" | cut -d: -f6)
autostart="$home/.config/autostart/dolphin-relay.desktop"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Prints the Caddyfile without anything of the relay's: the import line, and the site block that
# earlier versions wrote. Everything else stays as it is.
without_relay() {
  [ -f "$caddyfile" ] || return 0
  awk -v old="$old_marker" -v note="$note" -v import="$import_line" '
    $0 == old { skip = 1; next }
    skip { if ($0 == "}") skip = 0; next }
    $0 == note || $0 == import { next }
    /^[ \t]*$/ { blank = blank $0 "\n"; next }
    { printf "%s%s\n", blank, $0; blank = "" }
    END { exit skip }' "$caddyfile"
}

save_caddy_files() {
  if [ -f "$caddyfile" ]; then
    cp -p "$caddyfile" "$work/Caddyfile"
    # One copy of the file as it was before the relay first touched it. Never overwritten.
    [ -f "$caddyfile.before-dolphin-relay" ] || cp -p "$caddyfile" "$caddyfile.before-dolphin-relay"
  fi
  if [ -f "$sitefile" ]; then cp -p "$sitefile" "$work/site"; fi
}

restore_caddy_files() {
  if [ -f "$work/Caddyfile" ]; then cp -p "$work/Caddyfile" "$caddyfile"; else rm -f "$caddyfile"; fi
  if [ -f "$work/site" ]; then cp -p "$work/site" "$sitefile"; else rm -f "$sitefile"; fi
}

valid() { caddy validate --config "$caddyfile" --adapter caddyfile > "$work/validate.log" 2>&1; }

if [ "$1" = off ]; then
  systemctl disable --now dolphin-relay.service 2> /dev/null || true
  rm -f "$service" "$envfile"
  systemctl daemon-reload
  if [ -f "$caddyfile" ] && grep -qxF -e "$import_line" -e "$old_marker" "$caddyfile"; then
    save_caddy_files
    without_relay > "$work/new" || fail "could not recognise the relay's part of $caddyfile."
    cat "$work/new" > "$caddyfile"
    rm -f "$sitefile"
    if ! valid; then
      restore_caddy_files
      fail "Caddy does not accept $caddyfile without the relay. Nothing in it was changed."
    fi
    if systemctl is-active --quiet caddy; then systemctl reload caddy; fi
  fi
  install -d -o "$user" -g "$user" "$home/.config" "$home/.config/autostart"
  install -o "$user" -g "$user" -m 755 /usr/share/applications/dolphin-relay.desktop "$autostart"
  echo "Web control is off. The relay starts with the remote desktop again."
  echo "Start it now with its desktop icon."
  exit 0
fi

# True if a program other than the named one listens on the TCP port.
taken() {
  command -v ss > /dev/null || return 1
  ss -Hltnp "( sport = :$1 )" | grep -v "\"$2\"" | grep -q .
}

ask_port() {
  read -rp "HTTPS port for the web control [8443]: " https_port
  https_port=${https_port:-8443}
  [[ "$https_port" =~ ^[0-9]{4,5}$ ]] && [ "$https_port" -ge 1024 ] && [ "$https_port" -le 65535 ] ||
    fail "use a port number from 1024 to 65535."
  if taken "$https_port" caddy; then fail "another program already uses port $https_port."; fi
}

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

echo
echo "The main website of a domain opens by typing just  $domain"
read -rp "Should Dolphin-Relay be the main website of this domain? [Y/n] " main
https_port=443
case "$main" in
  [nN]*) ask_port ;;
esac

read -rp "Your (administrator) user name [admin]: " login
login=${login:-admin}
[[ "$login" =~ ^[A-Za-z0-9_.-]+$ ]] || fail "use letters and digits only for the user name."
echo "Choose a password of at least 12 characters. Nothing shows while you type."
read -rsp "Password: " password; echo
read -rsp "Same password again: " again; echo
[ "$password" = "$again" ] || fail "the two passwords differ."
[ "${#password}" -ge 12 ] || fail "the password is shorter than 12 characters."

# Caddy needs these two for the certificate. Check before anything is installed.
if taken 80 caddy || taken 443 caddy; then
  ss -ltnp '( sport = :80 or sport = :443 )'
  fail "another program already uses port 80 or 443."
fi

# Install only what is missing, so an existing Caddy is not upgraded or changed.
had_caddy=yes
command -v caddy > /dev/null || had_caddy=no
missing=()
[ "$had_caddy" = yes ] || missing+=(caddy)
command -v curl > /dev/null || missing+=(curl)
if [ "${#missing[@]}" -gt 0 ]; then
  if command -v apt-get > /dev/null; then
    apt-get update
    apt-get install -y "${missing[@]}"
  elif command -v dnf > /dev/null; then
    if [ "$had_caddy" = no ]; then
      dnf install -y 'dnf-command(copr)' || dnf install -y dnf-plugins-core || true
      dnf copr enable -y @caddy/caddy || true
    fi
    dnf install -y "${missing[@]}"
  elif command -v pacman > /dev/null; then
    pacman -S --noconfirm --needed "${missing[@]}"
  else
    fail "could not install ${missing[*]} automatically; install it manually first."
  fi
fi

public=$(curl -4 -fsS -m 8 -H "X-Is-Dolphin: 1" https://ip.dolphin-emu.org/ 2> /dev/null || true)
if [ -n "$public" ] && [ "$public" != "$resolved" ]; then
  echo "WARNING: $domain points to $resolved, but this server is $public."
  read -rp "Continue anyway? [y/N] " answer
  [ "$answer" = y ] || [ "$answer" = Y ] || fail "fix the domain first."
fi

# The relay's own port behind Caddy: 8080, or the next one no other program uses.
web_port=8080
while taken "$web_port" dolphin-relay || [ "$web_port" = "$https_port" ]; do
  web_port=$((web_port + 1))
  [ "$web_port" -le 8180 ] || fail "no free port between 8080 and 8180 for the relay."
done

# The relay checks the logins itself; it keeps only a salted hash of the password.
printf '%s\n' "$password" |
  runuser -u "$user" -- env HOME="$home" "$here/dolphin-relay" --set-admin "$login" ||
  fail "the login could not be saved."
unset password again

mkdir -p "$(dirname "$caddyfile")"
save_caddy_files
if [ "$had_caddy" = yes ]; then
  without_relay > "$work/rest" || fail "could not recognise the relay's old part of $caddyfile."
else
  # Caddy was installed just now: its sample welcome page is not anybody's site.
  : > "$work/rest"
fi

while true; do
  address=$domain
  [ "$https_port" = 443 ] || address="$domain:$https_port"
  cat > "$sitefile" <<END
# Written by Dolphin-Relay setup-web.sh, and rewritten every time it runs.
$address {
	request_body {
		max_size 10GB
	}
	reverse_proxy 127.0.0.1:$web_port {
		header_up Host 127.0.0.1:$web_port
	}
}
END
  chmod 644 "$sitefile"
  {
    cat "$work/rest"
    [ ! -s "$work/rest" ] || echo
    echo "$note"
    echo "$import_line"
  } > "$work/new"
  [ -f "$caddyfile" ] || { : > "$caddyfile"; chmod 644 "$caddyfile"; }
  cat "$work/new" > "$caddyfile"

  if valid; then break; fi
  cat "$work/validate.log"
  restore_caddy_files
  if [ "$https_port" = 443 ] && grep -q "ambiguous site definition" "$work/validate.log"; then
    echo
    echo "Another site already uses https://$domain. It stays as it is."
    ask_port
    [ "$https_port" != "$web_port" ] || fail "port $https_port is the relay's internal port."
    continue
  fi
  fail "Caddy does not accept the configuration (above). Your files are as they were.
If your $caddyfile holds a single site without { }, put braces around it and run this again."
done

systemctl enable caddy
if systemctl is-active --quiet caddy; then
  if ! systemctl reload caddy; then
    restore_caddy_files
    systemctl reload caddy || true
    fail "Caddy refused the configuration (journalctl -u caddy -n 30). Your files are as they were."
  fi
else
  systemctl restart caddy
fi

if command -v ufw > /dev/null && ufw status | grep -q "Status: active"; then
  ufw allow 80/tcp
  ufw allow "$https_port/tcp"
  ufw allow 443/tcp
fi
if command -v firewall-cmd > /dev/null && systemctl is-active --quiet firewalld; then
  firewall-cmd --permanent --add-service=http
  firewall-cmd --permanent --add-service=https
  [ "$https_port" = 443 ] || firewall-cmd --permanent --add-port="$https_port/tcp"
  firewall-cmd --reload
fi

rm -f "$autostart"
"$here/stop-relay.sh" "$user"
sleep 1
install -d -o "$user" -g "$user" "$home/Files"
# Kept apart from the service file, which every update of the package replaces.
echo "WEB_PORT=$web_port" > "$envfile"
chmod 644 "$envfile"
install -m 644 "$here/dolphin-relay.service" "$service"
systemctl daemon-reload
systemctl enable dolphin-relay.service
systemctl restart dolphin-relay.service

# Without a password the relay answers 401, which shows that it is up.
answers() {
  [ "$(curl -s -m 2 -o /dev/null -w '%{http_code}' "http://127.0.0.1:$web_port/api/state")" = 401 ]
}
for _ in 1 2 3 4 5 6 7 8 9 10; do
  answers && break
  sleep 1
done
answers ||
  fail "the relay does not answer. See: journalctl -u dolphin-relay -n 30 --no-pager"

echo
echo "Done. Open   https://$address   and log in as '$login'."
echo "The first time can take a minute, while the certificate is fetched."
echo "If the page does not load: journalctl -u caddy -n 30 --no-pager"
