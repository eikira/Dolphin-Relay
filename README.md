# Dolphin-Relay (beta)

A netplay room for the [Dolphin emulator](https://dolphin-emu.org) that nobody has to play from.
It passes button presses between players and runs **no emulation**, so a small server is enough.
Players use the normal, unmodified Dolphin.

**Current version:** relay 0.4.5 for **Dolphin 2609b**

| Guide | What is in it |
|---|---|
| [Using the relay](docs/USING.html) | Joining, games, controllers, saves, cheats |
| [Windows setup](docs/SETUP-WINDOWS.html) | Installer, firewall, router |
| [Linux server setup](docs/SETUP-LINUX-SERVER.html) | Debian 13 server from scratch, remote desktop, Falkon |
| [Web control](docs/WEB-CONTROL.html) (**Linux only**) | Control the server relay from a browser, without the remote desktop |
| [Building a release](docs/BUILDING.html) | The "Run workflow" button, self-hosted builds, new Dolphin versions |

The guides are web pages with a Copy button on every command. GitHub shows their source
instead of the page: download the repository (**Code > Download ZIP**) and open the files in
`docs/` in a browser.

## Download

Open **Releases** (right side of the repository page) and take the file for your system:

- `...-Setup.exe` for Windows
- `dolphin-relay_0.4.5_debian13_amd64.deb` for Debian 13
- `dolphin-relay_0.4.5_debian12_amd64.deb` for Debian 12 (Bookworm)
- `dolphin-relay_0.4.5_ubuntu24.04_amd64.deb` for Ubuntu 24.04 LTS
- `dolphin-relay_0.4.5_ubuntu26.04_amd64.deb` for Ubuntu 26.04 LTS
- `dolphin-relay_0.4.5_debian13_arm64.deb` for Debian 13 / Ubuntu ARM64
- `dolphin-relay-0.4.5-1.fedora.x86_64.rpm` for Fedora
- `dolphin-relay-0.4.5-1.el9.x86_64.rpm` for Rocky Linux 9 / AlmaLinux 9 / RHEL 9
- `dolphin-relay-0.4.5-linux-portable-x86_64.tar.gz` for Arch Linux, openSUSE, and other Linux distros
- `Dolphin-Relay-0.4.5-dolphin-2609b-macOS-arm64.zip` for macOS (Apple Silicon)

**Web control (running the relay from a browser) is available on Linux only.** The Windows and macOS
versions are controlled through their window.

## State of testing

| System | State |
|---|---|
| Debian 13 server | In use: joining, playing, Wii and GameCube saves, restart after reboot |
| Debian package (`.deb`) | New, being tried on a real server |
| Web control (Linux only) | Tested automatically and in a browser for 0.4.4, not yet on a real server |
| Version 0.4.5 (Auto buffer, Dolphin changes as source files) | Built and tested on Windows only; Linux and macOS not built yet |
| Windows | 0.4.5 builds and passes the automated tests; installer and real use not yet tried |
| macOS | New, not yet tried |
| Four real players at once | Not yet tried (automated test uses five) |

## Licence

GPL-2.0-or-later, like Dolphin. This project is not affiliated with the Dolphin team.
Games are not included and never will be.
