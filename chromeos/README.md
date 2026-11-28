# CloudAx for ChromeOS

## Quickest: CloudAx.html (Chrome, nothing to install)

Copy **[CloudAx.html](CloudAx.html)** to the Chromebox (e.g. My files) and open it. It opens CloudAx in Chrome on your
phone or PC — whichever answers. The first time, type the device's address (CloudAx on it → Pair a device → Receive
pairing request, e.g. `192.168.1.2:47102`); Chrome remembers it. The phone can also send a launcher that already has its
address (+ → Receive pairing request → Send launcher to Chromebox), and the web panel has **Save launcher**.
Same file as `web/public/launcher-template.html` (keep them in sync).

## Linux app (optional)

Runs in ChromeOS's **Linux development environment** (Crostini, Debian 12) on devices like the HP Chromebox G3.
Python 3 + **GTK 4 / libadwaita**, packaged as a `.deb` (~30 KB) whose dependencies come from Debian's own archive.

## What it does

| | |
|---|---|
| **Devices** tab | Pair with a Windows PC or Android phone running CloudAx (code from that device), see live status, open their shared folders: browse, download to `~/Downloads/CloudAx`, upload (SHA-256 checked), new folder, rename, delete. |
| **Share** tab | Share folders from the Chromebox: pick folders, create a pairing code, choose what each device may do (browse / upload & edit / delete), revoke. Deleted files go to the Linux Trash. |
| **This device** | Device name, key fingerprint. |
| Security | Same protocol v1 as the other apps. HTTPS (TLS 1.2+) with each device's key **pinned before any token is sent**. The Chromebox's EC P-256 key is created on first run in `~/.local/share/cloudax` (0600 — Crostini has no hardware key store). |
| Headless | `cloudax --headless` (or `systemctl --user enable --now cloudax-agent`) keeps sharing on without the window. |

## Install on the Chromebox

1. ChromeOS Settings → About ChromeOS → Developers → **Linux development environment** → Turn on (once).
2. Copy `cloudax_0.1.0_all.deb` into **Linux files**, double-click it in the Files app → **Install**
   (or in the Linux terminal: `sudo apt install ./cloudax_0.1.0_all.deb`).
3. Open **CloudAx** from the launcher (Linux apps).

## ChromeOS networking — read this

Linux apps run in a container behind ChromeOS's own NAT:

- **Opening your PC/phone from the Chromebox works directly.** Use **Pair by address** with the address shown in CloudAx on
  the PC (Settings) or phone (Share), e.g. `192.168.1.15:47102`. Automatic Wi-Fi discovery usually doesn't reach the container.
- **For the PC/phone to open the Chromebox**, forward the port once: ChromeOS Settings → About ChromeOS → Developers →
  Linux development environment → **Port forwarding** → add TCP `47102`. Then pair using the Chromebox's Wi-Fi address
  (ChromeOS Settings → Network) and that port.
- To share ChromeOS folders (Downloads, Google Drive), right-click them in the Files app → **Share with Linux** first;
  they appear under `/mnt/chromeos/…`.

## Build and test

```bash
bash packaging/build-deb.sh            # -> dist/cloudax_0.1.0_all.deb
python3 tests/test_core.py             # headless agent + client tests (needs python3-cryptography)
PYTHONPATH=. python3 -m cloudax        # run from source (needs python3-gi gir1.2-gtk-4.0 gir1.2-adw-1)
```

Tested so far (on Windows 11 via WSL + WSLg, Ubuntu 26.04, Python 3.14):
core tests (pinning, pairing, permissions, upload/download with SHA-256, rename/move/Trash, path traversal and symlink escape,
browser refusal, code lockout); Chromebox app ↔ Windows CloudAx in both directions over the real LAN; the GTK window renders.
**Not yet tested on a real Chromebox** (Debian 12, Python 3.11, GTK 4.8, libadwaita 1.2), and the GTK dialogs (pairing,
file choosers) were not clicked through.

`CLOUDAX_SNAPSHOT_DIR=/path` makes the window save a PNG of each tab (used for automated UI checks).
