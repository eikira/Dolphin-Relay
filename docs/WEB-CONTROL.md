# Web control (Linux server)

Control the relay from a browser on your PC or phone, over HTTPS with a password. No remote desktop
needed. The relay then runs without a window and starts with the server.

## What you need

- Dolphin-Relay **0.3** or newer installed from the `.deb`
- A domain name that points to the server (for example a No-IP name with its update client)
- Ports **TCP 80 and 443** free and reachable (80 is needed to get the certificate)

## Switch it on (PuTTY, as root)

```
/opt/dolphin-relay/setup-web.sh
```

It asks for the domain, a user name and a password (12 characters or more), installs
[Caddy](https://caddyserver.com), and starts everything. Then open `https://your-domain`.
Run it again to change the password. Games, saves and settings stay as they are.

## What the page can do

Select and rescan games, start and stop, players with ping, kick, lock, buffer, GameCube ports and
Wii Remotes, chat and log, upload and remove saves, open and close the room, room settings, restart.

Game files are still copied to `/home/dolphin/games` with WinSCP; then press **Rescan**.

## Switch it off again

```
/opt/dolphin-relay/setup-web.sh off
```

The relay is back as a window on the remote desktop.

## Security

- The relay's own web server only listens on the server itself (`127.0.0.1:8080`). From outside,
  everything goes through Caddy, which provides HTTPS and asks for the password.
- Anyone can find the address of a site with a certificate, so use a long password that you use
  nowhere else. There is no lock-out after wrong guesses.
- Programs running on the server itself can control the relay without the password.

## If something does not work

```
systemctl status dolphin-relay caddy --no-pager
journalctl -u dolphin-relay -n 30 --no-pager
journalctl -u caddy -n 30 --no-pager
```

## Optional: switch the remote desktop off

Only after the page works. It frees memory; PuTTY and WinSCP keep working.

```
systemctl disable --now vnc-dolphin
```

To get it back: `systemctl enable --now vnc-dolphin`
