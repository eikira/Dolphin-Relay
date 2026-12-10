# Web control

The web page runs the relay when there is no screen on the server (Linux only).

## Setup

Run once as `root` on the server:

    sudo /opt/dolphin-relay/setup-web.sh

The script asks for a name and password for the administrator, optionally a domain name for automatic
HTTPS, and starts the service. Without a domain, open `http://<server-ip>:8080` in a browser.

To switch it off again: `sudo /opt/dolphin-relay/setup-web.sh off`. You can also switch between Web
Control and the Desktop window from the **Toggle Dolphin-Relay Mode** icon on the `dolphin` desktop.

## Users

Two roles:

- **Administrator** — full access, and can add or remove other users.
- **User** — can manage games, saves and the room, and change their own password, but cannot change
  other users or the port.

The last administrator cannot be removed. Passwords need at least 12 characters. Each user can
update their own password from the **Change password** section on the page, and sign out cleanly
with **Log out**.

## What the page can do

Select and rescan games, upload and delete files, create, view and revoke 6-hour download links,
set the download speed limit (1–10 MB/s), start and stop, players with ping, kick, lock, buffer,
GameCube ports and Wii Remotes, chat and log, upload and remove saves, open and close the room,
room settings, restart, change password, log out.

Game files are still copied to `/home/dolphin/games` with WinSCP; then press **Rescan**.
