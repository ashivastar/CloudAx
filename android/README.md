# CloudAx for Android

Native Android app: **Kotlin + Jetpack Compose (Material 3)**, Android 10+ (minSdk 29, targetSdk 36).
No third-party libraries beyond AndroidX. Release APK ≈ 2.4 MB.

## What it does (working now)

| Feature | Details |
|---|---|
| Find your PC | LAN discovery over UDP multicast `239.255.67.88:47101`; PCs with network access on show as "ready to pair". Or enter the address (e.g. `192.168.1.15:47102`). |
| Pairing | One-time code from the Windows app. Before pairing the phone shows the PC's key fingerprint to compare with the PC's Overview page. |
| Secure connection | HTTPS (TLS 1.2) **pinned to the PC's device key**: the phone trusts only the key it paired with, no certificate authorities. Cleartext is disabled app-wide. |
| Phone identity | EC P-256 key in the Android Keystore (v2, also signs the phone's TLS handshakes); fingerprint shown under "This phone" and "Share". |
| Token storage | Bearer tokens encrypted with an AES-256-GCM Keystore key; excluded from cloud backup and device transfer. |
| Devices | Live status every 5 s while the app is open: online/offline, response time, Windows version, IP, shared folders, permissions. Follows the PC if its IP changes. |
| Files | Browse shared folders, download to `Downloads/CloudAx` (MediaStore, no storage permission), upload from any app via the system picker (SHA-256 checked by the PC), new folder, rename, delete (PC Recycle Bin). |
| Transfers | Progress, cancel, history for the session. |
| Permissions | What the phone may do is set on the PC; the app shows it and hides actions it can't do. |
| Share from the phone | **Share** tab: pick folders with the system folder picker, create a pairing code, choose what each PC may do (browse, upload & edit, delete), revoke. The phone runs the same protocol v1 API over HTTPS with a certificate from its Keystore key (port 47102). |

Sharing runs only while CloudAx is open on screen. Android doesn't allow sharing the whole storage, the Download folder
root or the phone root; pick a folder such as Documents or DCIM. Files a PC deletes are removed permanently.

Not yet: folder sync, connections outside the home network, background transfers and background sharing
(Android may pause the app when it's not on screen; keep it open for large files).

## Build

Needs Android Studio (or its JDK 21 + Android SDK with platform 37).

```powershell
$env:JAVA_HOME = "C:\Program Files\Android\Android Studio1\jbr"
.\gradlew.bat assembleRelease     # -> app\build\outputs\apk\release\app-release.apk
.\gradlew.bat assembleDebug       # -> app\build\outputs\apk\debug\app-debug.apk
```

`local.properties` (not in git) must point at the SDK: `sdk.dir=C\:\\Users\\<you>\\AppData\\Local\\Android\\Sdk`.

The release APK is signed with the local **debug key** so it can be sideloaded for testing.
Google Play needs your own upload key: create one in Android Studio (Build → Generate Signed Bundle) and use an `.aab`.

## Install on a phone

1. On the PC: CloudAx → Settings → turn on **Allow phones and devices on this network** (Windows Firewall: allow on Private networks).
2. Copy `app-release.apk` to the phone and open it (allow "Install unknown apps" for your file manager once), or `adb install app-release.apk`.
3. In the app: tap the PC under "On this Wi-Fi" (or **Pair a PC** → address), compare the fingerprint, enter the code from CloudAx → Pairing.

## Layout

```
app/src/main/java/com/axaption/cloudax/
  core/   Identity (Keystore key, fingerprint), SecureStore (paired devices, encrypted tokens)
  net/    Agent (pinned HTTPS client for protocol v1), Discovery (UDP multicast)
  ui/     Theme, screens (devices, pairing, device, files, transfers, this phone)
  AppModel.kt   state, polling, transfers
```
