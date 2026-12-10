# Windows

1. Download `Dolphin-Relay-...-Setup.exe` from **Releases** and run it.
   The installer is not signed, so Windows may say it protected your PC:
   **More info > Run anyway**.
2. On first start Windows Firewall asks about network access: **Allow**.

Settings, saves and the log are in `Dolphin-Relay` in your user folder.

## Who can reach it

| Players | What is needed | Address to give them |
|---|---|---|
| Same PC | nothing | `127.0.0.1` |
| Same home network | firewall allowed | the PC's local IP (`ipconfig`, "IPv4 Address") |
| Internet | forward **UDP 2626** in your router to this PC | **Copy IP** |

Players on the internet see your home IP address. Some internet providers do not allow incoming
connections at all (carrier-grade NAT).
