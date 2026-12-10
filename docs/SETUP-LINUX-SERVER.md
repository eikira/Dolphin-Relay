# Debian 13 server from scratch

Commands are for PuTTY, logged in as `root`.

## 1. Basic packages

```
apt update
apt install -y xfce4 xfce4-terminal dbus-x11 dbus-user-session tigervnc-standalone-server tigervnc-tools htop unzip thunar-archive-plugin xarchiver 7zip falkon
adduser dolphin
runuser -l dolphin -c vncpasswd
```

| Package | What it is for |
|---|---|
| xfce4, xfce4-terminal | Light desktop and its terminal |
| dbus-x11, dbus-user-session | Background services for the desktop |
| tigervnc-... | Remote desktop |
| htop | CPU and memory use |
| unzip | Unpacks zip files in the terminal: `unzip "file name.zip"` |
| thunar-archive-plugin, xarchiver, 7zip | Right-click, Extract Here |
| falkon | Web browser (optional; close it when you are done, it uses memory) |

## 2. Swap (emergency memory)

Check with `free -h`. Only if Swap shows `0B`:

```
fallocate -l 1G /swapfile && chmod 600 /swapfile && mkswap /swapfile && swapon /swapfile && echo '/swapfile none swap sw 0 0' >> /etc/fstab
```

## 3. Remote desktop at every boot

Paste the whole block:

```
cat > /etc/systemd/system/vnc-dolphin.service <<'END'
[Unit]
Description=VNC desktop for user dolphin
After=network.target

[Service]
User=dolphin
PAMName=login
WorkingDirectory=/home/dolphin
ExecStart=/usr/bin/tigervncserver :1 -fg -localhost yes -geometry 1280x720 -xstartup /usr/bin/startxfce4
ExecStop=/usr/bin/tigervncserver -kill :1
Restart=on-failure

[Install]
WantedBy=multi-user.target
END
systemctl daemon-reload
systemctl enable --now vnc-dolphin
systemctl set-default multi-user.target
```

The desktop only listens inside the server (`-localhost yes`), so connect through SSH:

- PuTTY: `Connection > SSH > Tunnels`, source port `5901`, destination `localhost:5901`, **Add**,
  save the session and log in.
- TigerVNC Viewer on Windows: connect to `localhost:5901`.

## 4. Install the relay

1. On your PC, download the `.deb` file from **Releases**.
2. With WinSCP, copy it to the folder `/home/dolphin/` on the server.
3. In PuTTY, logged in as `root`, paste this (right-click pastes) and press Enter:

   ```
   apt install -y /home/dolphin/dolphin-relay_*_amd64.deb
   ```

That is all. It fetches everything the relay needs by itself. A note about an "unsandboxed"
download is harmless. Start the relay with its desktop icon.

**Updating:** close the relay and do the same three steps. Games, saves and settings stay.

Double-clicking the `.deb` on a new server does nothing: Debian with XFCE has no tool for that.

### Optional: install updates by right-click

Not needed for the relay. Only if you would rather not use PuTTY for updates; set it up once.

1. In PuTTY: `apt install -y pkexec`
2. On the remote desktop, in the file manager: **Edit > Configure custom actions > +**
   - Name: `Install package`
   - Command: `xfce4-terminal --hold -x pkexec apt install -y %f`
   - Appearance Conditions tab: File Pattern `*.deb`, tick only **Other Files**

After that: close the relay, right-click the `.deb`, **Install package**, enter the root password.

The package also adds a rule so the "color managed device" password popup does not appear.
