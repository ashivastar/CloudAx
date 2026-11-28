# CloudAx

Self-hosted private device network by **Axaption**: Windows, Android and ChromeOS native apps,
plus a lightweight web control panel at `connect.axaption.com`.

> One private network. All personal devices. Complete ownership.

## Folder layout

| Folder | What | Status |
|---|---|---|
| `web/` | Web control panel (Next.js + TypeScript) | Working — shows **live data** from paired devices |
| `windows/` | Windows app (C++20, Win32 + Direct2D, MSIX) | Working — see `windows/README.md` |
| `android/` | Android app (Kotlin + Compose) | Working on the same Wi-Fi — see `android/README.md` |
| `chromeos/` | ChromeOS / Linux app (Python + GTK 4, `.deb`) | Working, tested in WSL — see `chromeos/README.md` |
| `protocol/` | Shared protocol spec | v1 draft |
| `docs/` | Architecture notes | draft |

## Design rule: the website is not a copy of the native apps

The web panel is a **control panel and file-access interface**. It never pretends to be a VPN.

| Native apps own | Web panel owns |
|---|---|
| Device identity, shared folders, permissions | Pairing this browser, device list and live status |
| Local agent API, LAN discovery | Browse / upload / download / rename / move / delete in shared folders |
| Folder sync engine (later), networking (later) | Transfer progress, diagnostics, notifications |

A browser can only reach a device's files while the CloudAx app is running on that device,
and can never raise its own permissions — those are set on the device.

## Try it (Windows PC)

```powershell
cd windows; .\build.ps1; .\build\Release\CloudAx.exe
```

```powershell
cd web; npm install; npm run dev
```

1. In CloudAx: **Shared folders → Add folder**, then **Pairing → Create pairing code**.
2. Open http://localhost:3000 → **Pair device**, enter the code.
3. In CloudAx → **Connected apps**, allow *Upload & edit* / *Delete* for the browser if you want them.

## What works today, and what doesn't yet

**Working and tested on Windows 11 Pro**
- Pairing browser ↔ Windows app with one-time codes; read-only by default; revocation.
- Real device status (OS, build, IP, response time), online/offline detection and automatic reconnect.
- Real file listing, download (byte-exact, resumable), upload (SHA-256 verified by the device), new folder, rename, move, delete to Recycle Bin.
- Security checks: bad Host / Origin rejected, unpaired requests rejected, permissions enforced on the device, path traversal and Windows reserved names refused.
- Android phone ↔ Windows PC: pairing, browse, download, upload, new folder and delete over HTTPS pinned to the PC's key
  (tested on the Android 17 emulator and on a real phone over home Wi-Fi).
- Windows PC → Android phone (phone shares folders): pairing with a code shown on the phone, browse, download, upload,
  new folder, delete — HTTPS pinned to the phone's Keystore key (tested on the Android 17 emulator).
- ChromeOS app ↔ Windows PC, both directions over the real LAN: pairing, browse, download and upload with matching
  SHA-256 (ChromeOS app run in WSL; not yet on a real Chromebox).
- Windows Firewall check with a one-click, UAC-approved fix (rules for Private networks only). The warning was tested;
  the Fix button's UAC flow itself was exercised by hand earlier with the same rules, not through the button.
- Rename from the phone and from the PC is built but not yet tested.

**Not yet**
- Connections from outside the home network: needs the coordination server (connect.axaption.com) and NAT traversal.
- Testing on a real Chromebox, folder sync, background sharing/transfers on Android, WireGuard networking.
- Accounts / sign-in on connect.axaption.com.
