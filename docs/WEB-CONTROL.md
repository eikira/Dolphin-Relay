# Web control (Linux server)

Control the relay from a browser on your PC or phone, over HTTPS with a password. No remote desktop
needed. The relay then runs without a window and starts with the server.

## What you need

- Dolphin-Relay **0.4** or newer installed from the `.deb`
- A domain name that points to the server (for example a No-IP name with its update client)
- Ports **TCP 80 and 443** free and reachable (80 is needed to get the certificate)

## Switch it on (PuTTY, as root)

```
/opt/dolphin-relay/setup-web.sh
```

It asks for the domain, your administrator name and password (12 characters or more), installs
[Caddy](https://caddyserver.com), and starts everything. Then open `https://your-domain`.
Run it again to change your password. Games, saves, settings and other users stay as they are.

**Updating from 0.3:** run `setup-web.sh` once after installing, or the page will keep asking for a
password.

## Users

As administrator you see **Users of this page**. Add a name and a password (12 characters or more)
for each friend; adding an existing name changes that password. Users can do everything on the page
**except** add or remove users. The log and room chat say who started, stopped or changed the game.

## What the page can do

Select and rescan games, upload and delete files, create, view and revoke 6-hour download links,
set the download speed limit (1–10 MB/s), start and stop, players with ping, kick, lock, buffer,
GameCube ports and Wii Remotes, chat and log, upload and remove saves, open and close the room,
room settings, restart.

Game files are still copied to `/home/dolphin/games` with WinSCP; then press **Rescan**.

## Switch it off again

```
/opt/dolphin-relay/setup-web.sh off
```

The relay is back as a window on the remote desktop.

## Security

- The relay's own web server only listens on the server itself (`127.0.0.1:8080`). From outside,
  everything goes through Caddy, which provides HTTPS. The relay checks the logins and stores
  passwords only as salted hashes (`/home/dolphin/relay/web-users.json`).
- Anyone can find the address of a site with a certificate, so use a long password that you use
  nowhere else. After 5 wrong passwords an address is locked out for 10 minutes.
- Give users only to people you trust: they can close the room, remove saves and restart the relay.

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
