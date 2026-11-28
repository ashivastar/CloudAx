# CloudAx

Self-hosted private device network by **Axaption**: Windows, Android and ChromeOS native apps,
plus a lightweight web control panel at `connect.axaption.com`.

> One private network. All personal devices. Complete ownership.

## Folder layout

| Folder | What | Status |
|---|---|---|
| `web/` | Web control panel (Next.js, static export) | Working — served by the Windows app; use it from Chrome on a Chromebox |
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

## Use it from a Chromebox (Chrome browser)

The Windows app serves the web panel itself:

1. On the PC: CloudAx → Settings → turn on **Allow phones and devices on this network** (and **Fix** if it shows a firewall warning).
2. On the Chromebox, open Chrome at the address Settings shows, e.g. **https://192.168.1.15:47102**.
3. Chrome warns *"Your connection is not private"* because the certificate is the PC's own key, not a public one.
   Choose **Advanced → Proceed** once. (The panel later shows the PC's key — compare it with the PC's Overview page.)
4. Tap **+** → **Send pairing request** → **Send pairing request**, then **Accept** on the PC (CloudAx → Pair a device).
   Or type the code from the PC instead. Then open **Files**.
5. Optional: on the PC → Connected apps, allow **Manage pairing** for the Chromebox. Its **+ → Receive pairing request**
   then shows the PC's IP, Wi-Fi and code, and lets you accept requests and pair phones from the Chromebox.

On the PC itself the same panel is at **http://127.0.0.1:47100** (no warning).

**Share the Chromebox's folders too:** in the panel open **Share folders → Share a folder** and pick a folder
(Chrome asks for permission). While that tab stays open, the PC (Phones & devices → *Browsers sharing with this PC*)
and the phone (as "*browser* · *folder*" in the PC's folder list) can browse it, download, upload, create folders and delete.
After Chrome restarts, click **Resume sharing** once.

## Chromebox ↔ phone, without the PC

The phone serves the panel too, so a Chromebox can pair straight with it:

1. Phone: CloudAx → **+ → Receive pairing request** → turn on receiving → **Send launcher to Chromebox** (Quick Share, Drive…).
2. Chromebox: open **CloudAx.html** from My files. Chrome opens CloudAx on the phone (first time: *Advanced → Proceed*).
3. Chromebox: **+ → Send pairing request**, then **Accept** on the phone.
4. Chromebox: **Share folders → Share a folder**. The phone shows it under Devices → *Browsers sharing with this phone*
   and can browse, download, upload, rename, move and delete there. The phone's own shared folders appear in **Files** on the Chromebox.

A panel that's already paired with the PC lists phones the PC sees under *Phones and PCs nearby* → **Pair this browser**,
and **Save launcher** (Pair a device page) makes a CloudAx.html that opens whichever paired device answers.
Limits: the phone needs CloudAx open with Share on, and the Chromebox's sharing stops when its CloudAx tab closes —
a browser can't run in the background or accept connections.

## Pairing: Receive or Send

Every app has **Pair a device** (the **+** button in the middle of the bottom bar on the phone and in the web panel):

| Tab | What it shows |
|---|---|
| **Receive pairing request** | This device's IP address and port, Wi-Fi name, key (each with **Copy**), a one-time code, and requests from other devices to **Accept** or **Reject** |
| **Send pairing request** | Devices found on the Wi-Fi (**Scan** looks at every address), and pairing by IP address with or without a code |

One Accept pairs both ways when the sender accepts connections too (a phone with Share on, a PC with network access on).
A browser can't accept connections, so the Chromebox receives *through the PC* (needs **Manage pairing**, see above).
The phone shows the Wi-Fi name only after you allow Location (Android's rule); the PC shows it directly.

## All three devices together

The Windows PC is the hub. Each device shares its own folders and sees the others':

| Device | Shares its folders with | Opens folders of |
|---|---|---|
| Windows PC | Phone, browser (directly) | Phone (Phones & devices), browser (Browsers sharing with this PC) |
| Android phone | PC directly; browser through the PC | PC, plus the browser's folders the PC passes on |
| Chromebox (Chrome) | PC and phone through the PC (**Share folders** page) | PC, plus the phone's folders the PC passes on (**Files**) |

Folders passed on by the PC show the owner's name, e.g. *"Λ Shiva · Camera"*, and keep the owner's rules (read-only,
what the owner allowed the PC to do).
The ChromeOS Linux app in `chromeos/` stays available as an alternative.

**Later on axaption.com:** `npm run build` in `web/` produces plain files in `web/out/` that can be hosted anywhere
(e.g. connect.axaption.com). The PCs already allow that origin (CORS + Chrome Private Network Access). Until each device
has a certificate browsers trust, the one-time warning in step 3 is still needed.

## Try it (Windows PC)

```powershell
cd windows; .\build.ps1; .\build\Release\CloudAx.exe
```

```powershell
cd web; npm install; npm run build   # static panel -> web/out, embedded into CloudAx.exe by windows\build.ps1
```

For panel development: `npm run dev` (http://localhost:3000, talks to the CloudAx app on the same PC).

1. In CloudAx: **Shared folders → Add folder**.
2. Open http://localhost:3000 → **+ → Send pairing request**, then **Accept** in CloudAx → Pair a device (or use a code).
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
- Rename from the phone and from the PC is built but not yet tested. Move was added to the PC's view of phone/browser
  folders and to the phone app; also not yet tested on real devices (Android-hosted folders can't be moved: 501).
- Chromebox ↔ phone without the PC: phone serves the panel (all 88 files, correct types/caching), CORS allows panels on
  CloudAx devices and refuses other origins (403), browser pairing request accepted on the phone, browser share shown on
  the phone, list / download (file content matched) / rename / upload (200 KB received) through the phone's relay, launcher
  file shared from the phone and opening the reachable device. Tested on the Android 17 emulator with a script playing the
  browser (the in-app test browser can't click through the phone's certificate warning); not yet on a real Chromebox.
- Pairing requests (no code): browser → PC (accepted on the PC), Android emulator → PC (found by Scan, accepted on the PC),
  PC → Android emulator (accepted on the phone, paired both ways), reject, self-pairing refused, code created from the
  browser with Manage pairing, network scan. Tested on this PC and the Android 17 emulator; not yet on a real phone or Chromebox.
- Browser shares through the PC (relay): tested on this PC with Chrome's private storage as the shared folder — list,
  download, upload (5 MB, SHA-256 matched on disk and back), duplicate upload 409, bad checksum 422, new folder,
  rename, delete; 6–9 ms per operation. Not yet tested: Chrome's folder picker on a real Chromebox, a phone opening
  browser folders, the PC's *Browsers sharing with this PC* screen, and the phone-folder proxy (ia~). Operations were
  much slower while the sharing tab was hidden; keep the CloudAx tab visible for now.

**Not yet**
- Connections from outside the home network: needs the coordination server (connect.axaption.com) and NAT traversal.
- Testing on a real Chromebox, folder sync, background sharing/transfers on Android, WireGuard networking.
- Accounts / sign-in on connect.axaption.com.
