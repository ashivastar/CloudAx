# CloudAx

Self-hosted private device network by **Axaption**: Windows, Android and ChromeOS native apps,
plus a lightweight web control panel at `connect.axaption.com`.

> One private network. All personal devices. Complete ownership.

## Repository layout

| Path | What | Status |
|---|---|---|
| `web/` | Web control panel (Next.js + TypeScript) | **Round 1 — built, running in demo mode** |
| `protocol/` | Shared protocol spec (records, API, signaling) | v1 draft |
| `docs/` | Architecture notes | draft |
| `apps/windows/` | Rust + Tauri, WireGuardNT | next round |
| `apps/android/` | Kotlin, VpnService | next round |
| `apps/chromeos/` | Rust (Crostini / Linux) | next round |
| `server/` | Coordination + signaling + relay (Rust) | next round |

## Design rule: the website is not a copy of the native apps

The web panel is a **control panel and file-access interface**. It never pretends to be a VPN.

| Native apps own | Web panel owns |
|---|---|
| WireGuard private networking, OS integration | Sign-in, device list and status |
| Background service, auto-reconnect | Pairing and authorization, permissions |
| Folder sync engine (change detection, versions) | Sync **status**, pause/retry, conflict decisions |
| Full filesystem access to shared folders | Browse / upload / download / rename / move / delete in folders shared *with the web* |
| Large transfers, LAN discovery (mDNS) | Small/medium transfers (≤ 512 MB) over WebRTC |
| Remote services, remote commands | Diagnostics of the browser and device reachability |

A browser can only reach a device's files while the CloudAx app is running on that device.

## Running the web panel

```powershell
cd web
npm install
npm run dev
```

Open http://localhost:3000 and choose **Continue in demo mode**.

Other scripts: `npm run build`, `npm start`, `npm run typecheck`.

## What is real vs. simulated (round 1)

**Real, working now**
- Full UI: dashboard, devices, device detail, files, transfers, sync, pairing, diagnostics, settings; dark/light theme; mobile layout.
- Browser device identity: Ed25519 key pair (ECDSA P-256 fallback) generated with WebCrypto, non-extractable, stored in IndexedDB; SHA-256 fingerprint; key rotation.
- SHA-256 integrity hash of every uploaded file; files uploaded in the tab can be downloaded back byte-for-byte.
- Diagnostics: real browser capability checks and a real WebRTC ICE candidate test (optional self-hosted STUN URL, CGNAT range detection).
- Permission model: new devices get nothing until fingerprint check + authorize; remote commands off by default with an extra confirmation.

**Simulated (no server / native apps yet)**
- Sign-in is local to the browser (no password).
- Devices, shared folders, file listings, sync jobs and connection paths are sample data in `localStorage`.
- Transfer speed/progress is simulated per connection path; downloads of sample files give a placeholder `.demo.txt`.

All simulation lives in `web/src/lib/store.ts` behind named actions, so the real HTTPS/WebSocket/WebRTC client can replace it without UI changes. The contract it must meet is in `protocol/PROTOCOL.md`.
