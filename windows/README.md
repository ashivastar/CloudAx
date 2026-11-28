# CloudAx for Windows

Native Windows 10/11 app. **C++20, Win32 + Direct2D/DirectWrite**, no external dependencies,
static runtime: a single ~590 KB `CloudAx.exe`. Packaged as MSIX for the Microsoft Store.

## What it does (working now)

| Feature | Details |
|---|---|
| Device identity | ECDSA P-256 key in Windows key storage (CNG), private key non-exportable. Fingerprint = SHA-256 of the public key. |
| Local agent API | HTTP on **127.0.0.1:47100 only** (loopback; not reachable from the network). Used by the web panel. See `../protocol/PROTOCOL.md` §6. |
| Pairing | One-time 8-character code, valid 5 min, single use, cancelled after 5 wrong tries. New apps get read-only access. |
| Permissions | Per paired app: browse/download, upload/edit, delete, diagnostics. Changed only in this app. |
| Shared folders | Only chosen folders are reachable. Drive roots, Windows, Program Files and AppData are refused. Per-folder web access and read-only switches. |
| File operations | List, download (with resume/Range), upload (streamed to disk, SHA-256 verified), new folder, rename, move, delete (to Recycle Bin). |
| Path safety | Every path checked component by component: no `..`, `:` (ADS), reserved names (CON, NUL…), symlinks or junctions. |
| LAN discovery | UDP multicast `239.255.67.88:47101`, TTL 1. Finds other CloudAx devices; finding a device grants nothing. |
| Web protection | Host-header check (DNS rebinding), CORS allow-list (`localhost:3000`, `connect.axaption.com`), bearer tokens stored only as SHA-256 hashes. |
| App | Dark/light theme following Windows, per-monitor DPI, tray icon, close-to-tray, start with Windows, activity log. |

Not yet: internet connections (needs the coordination server), WireGuard tunnel, folder sync, transfers to phone/Chromebox.

## Build

Needs Visual Studio 2022/2026 (or Build Tools) with **Desktop development with C++**.

```powershell
.\build.ps1            # -> build\Release\CloudAx.exe and build\Release\CloudAx-Setup-0.1.0.exe
.\build.ps1 -Debug     # -> build\Debug\...
```

## Installer (CloudAx-Setup-0.1.0.exe)

A ~780 KB per-user installer written in C++ (`installer/Setup.cpp`) with `CloudAx.exe` embedded. No admin rights.

| | |
|---|---|
| Installs to | `%LOCALAPPDATA%\Programs\CloudAx\` (`CloudAx.exe`, `Uninstall CloudAx.exe`) |
| Shortcuts | Start menu; desktop (optional checkbox) |
| Settings > Apps | Registered under HKCU with name, version, publisher, icon, size, uninstall command |
| Update | Run a newer Setup: it closes the running app, replaces it, keeps settings and pairings |
| Uninstall | Settings > Apps > CloudAx, or `"Uninstall CloudAx.exe" /uninstall`. Optional checkbox also deletes settings, pairings and the device key. Shared folders are never touched. |
| Silent | `CloudAx-Setup-0.1.0.exe /quiet`, `"Uninstall CloudAx.exe" /uninstall /quiet` |

The installer is not code-signed yet, so Windows SmartScreen shows "Windows protected your PC" the first time
(More info → Run anyway). A code-signing certificate, or publishing through the Microsoft Store, removes that.

## Microsoft Store package

```powershell
.\build.ps1
.\packaging\make-msix.ps1   # -> build\CloudAx-0.1.0.0-x64.msix (unsigned)
```

Before uploading in Partner Center:
1. Reserve the app name **CloudAx** in Partner Center.
2. Copy the **Package/Identity/Name** and **Publisher** values from *Product identity* into `packaging/AppxManifest.xml`.
3. Re-run `make-msix.ps1` and upload the `.msix`. The Store signs it.

To install the package on your own PC before submitting, it must be signed with a certificate your PC trusts
(e.g. a self-signed one added to *Trusted People*). That changes your PC's trust settings, so do it deliberately.

Icons: `python tools/make_icons.py .` regenerates `res/cloudax.ico` and `packaging/Assets/*.png`.

## Layout

```
src/core/   App state, config, identity (CNG), file service, system info, JSON, utilities
src/net/    HTTP server (Winsock), agent API routes, LAN discovery
src/ui/     Main window (Direct2D), tray
res/        Icon, version info, manifest (PerMonitorV2, UTF-8)
packaging/  MSIX manifest, Store assets, make-msix.ps1
```

Data lives in `%LOCALAPPDATA%\CloudAx\` (`config.json`, `cloudax.log`). Tokens, keys and pairing codes are never logged.

## Built-in web panel

`build.ps1` embeds the static export of `../web` (`web/out`, from `npm run build`) into `CloudAx.exe` as resources
(`tools/embed_web.py`). The agent serves it outside `/api/`:

- `http://127.0.0.1:47100/` — on this PC
- `https://<pc-ip>:47102/` — from a Chromebox or another computer (accept the self-signed certificate once)

Requests from the panel are same-origin. Other browser origins must be on the allow-list
(`http://localhost:3000`, `https://connect.axaption.com`, the configured `webPanelUrl`) and get CORS +
`Access-Control-Allow-Private-Network`. Build files are cached as immutable; pages are `no-cache`.

## Opening folders on a phone (Phones & devices)

The **Phones & devices** page makes this PC a client of a phone running CloudAx with **Share** on:
pair with the code the phone shows (the PC shows the phone's key first), then open its shared folders to download,
upload (SHA-256 checked by the phone), create folders and delete. Downloads go to `Downloads\CloudAx`.
Connections use TLS 1.2 via Schannel with the phone's key **pinned before the token is sent**; tokens for phones are
stored DPAPI-encrypted in `config.json`.

## Phones and other devices (LAN)

Settings → **Allow phones and devices on this network** starts an HTTPS listener on port 47102 (all networks by default).
Its TLS certificate is made with this PC's device key (CNG, non-exportable), so paired phones pin the same fingerprint
shown on the Overview page. Only apps paired with a code can use it; browsers are refused there.
If Windows Firewall would block phones (network set to Public, or no rule for CloudAx), Settings and Pairing show a
warning with **Fix**: after a UAC prompt, CloudAx adds inbound rules for TCP 47102 / UDP 47101 on **Private** networks only
and, if you confirm, marks the current network Private. Developer option in `config.json`: `"lanBind": "127.0.0.1"` keeps
the listener on loopback (useful with the Android emulator, which reaches the PC at `10.0.2.2`).
