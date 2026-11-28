# CloudAx Protocol v1 (draft)

Shared by every client (Windows, Android, ChromeOS, Web) and the coordination server.
TypeScript mirror of the records: `web/src/lib/protocol.ts`. The Rust core must use the same field names
(serde `camelCase`) so JSON and Protocol Buffers encodings map 1:1.

## 1. Identity

- Every device (including each browser) owns a key pair. Native: Ed25519 (identity) + X25519 (WireGuard). Web: Ed25519 via WebCrypto, ECDSA P-256 fallback.
- **Fingerprint** = first 16 bytes of `SHA-256(SPKI public key)`, uppercase hex in groups of 4: `8F2A-11C9-…`.
- Private keys never leave the device. Browser keys are generated non-extractable.
- The server stores only public keys. Trust between devices is the owner's explicit authorization, not server say-so.

## 2. Authentication (web)

1. `POST /api/v1/auth/login` `{ email, password }` → `{ challenge }` (32 random bytes, base64, 60 s TTL)
2. Browser signs the challenge with its device key → `POST /api/v1/auth/verify` `{ challenge, signature, publicKeySpki }`
3. Server sets an `HttpOnly; Secure; SameSite=Strict` session cookie, 12 h lifetime, bound to that browser key.

Rate limit: 5 login attempts / minute / IP + account lockout backoff.

## 3. REST API (`https://connect.axaption.com/api/v1`)

| Method | Path | Purpose | Record |
|---|---|---|---|
| GET | `/session` | Current session | `Session` |
| POST | `/auth/logout` | End session | — |
| GET | `/devices` | Paired devices + live status | `Device[]` |
| PATCH | `/devices/:id` | Rename | `Device` |
| POST | `/devices/:id/authorize` | Authorize after fingerprint check | `Device` |
| PUT | `/devices/:id/permissions` | Set web permissions | `Device` |
| DELETE | `/devices/:id` | Revoke (key distrusted everywhere) | — |
| POST | `/pair` | `{ code, name }` → pending device | `Device` |
| GET | `/devices/:id/folders` | Shared folders | `SharedFolder[]` |
| PUT | `/folders/:id/web-access` | Toggle web access | `SharedFolder` |
| GET | `/sync` | Sync job status | `SyncJob[]` |
| POST | `/sync/:id/{pause,resume,retry,resolve}` | Sync control | `SyncJob` |
| GET | `/notices` | Notifications | `Notice[]` |

**File operations are NOT REST calls to the server.** They go to the device itself over the
encrypted peer channel (§5), so file names and contents never touch the server.

## 4. Signaling (`wss://signal.axaption.com/v1`)

JSON messages, each `{ type, id, from, to, body }`, all signed by the sender's device key:

| type | body |
|---|---|
| `presence` | `{ presence, path, latencyMs, quality }` |
| `offer` / `answer` | `{ sdp }` (WebRTC) or `{ wgPublicKey, endpoints[] }` (native) |
| `candidate` | `{ candidate }` |
| `relay-request` | `{ sessionId }` → relay allocates an authenticated slot |

Server relays signaling only between devices of the same owner that are authorized for each other.

## 5. Peer channel (device ↔ device / browser ↔ device)

- Native ↔ native: WireGuard tunnel; app traffic over QUIC inside it.
- Browser ↔ native: WebRTC data channel (DTLS), plus an app-layer handshake where both sides sign the
  DTLS fingerprints with their device keys (prevents a malicious signaling server from MITM-ing).
- Relay fallback forwards encrypted packets only; it cannot read them.

### File RPC over the peer channel

| op | request | response |
|---|---|---|
| `fs.list` | `{ folderId, path }` | `FileEntry[]` |
| `fs.mkdir` | `{ folderId, path, name }` | `FileEntry` |
| `fs.rename` | `{ fileId, name }` | `FileEntry` |
| `fs.move` | `{ fileId, targetPath }` | `FileEntry` |
| `fs.delete` | `{ fileId }` | — |
| `fs.get` | `{ fileId, offset }` | stream of 256 KiB chunks |
| `fs.put` | `{ folderId, path, name, size, sha256, offset }` | stream; device verifies SHA-256 |

Rules enforced **on the device**, not just in the UI:
- Paths are resolved inside a shared folder root; `..`, absolute paths and symlinks out of the root are rejected.
- Every op checks the caller's `Permission` list for that device.
- Resume = restart `fs.get` / `fs.put` at the last acknowledged `offset`.

## 6. Local agent API (implemented in the Windows app)

Served by each native app on two listeners with the same routes:

| Listener | Address | Used by |
|---|---|---|
| Loopback | `http://127.0.0.1:47100` | The web panel in a browser on the same PC |
| LAN | `https://<pc-ip>:47102`, TLS 1.2 | Paired phones and devices on the same network. **Off until the user turns it on.** |

The LAN certificate is self-signed **with the device identity key**, so SHA-256 of the certificate's
SubjectPublicKeyInfo equals the device fingerprint. Clients pin that fingerprint (no CA, host name not checked).
Both listeners also serve the web panel (static files) for paths outside `/api/`. Browser requests are accepted when
same-origin (the panel served by that device) or from an allow-listed origin (`http://localhost:3000`,
`https://connect.axaption.com`, the configured panel URL) with CORS and Private Network Access headers;
other origins get 403. All bodies are JSON unless noted.

Guards on every request:
- `Host` must be `127.0.0.1:47100`, `localhost:47100` or `[::1]:47100` (blocks DNS-rebinding).
- `Origin`, when present, must be `http://localhost:3000`, `http://127.0.0.1:3000`, `https://connect.axaption.com`
  or the configured web panel URL. Preflight answers include `Access-Control-Allow-Private-Network: true`.
- Authenticated routes need `Authorization: Bearer <token>`. The device stores only SHA-256(token).

| Method | Path | Auth | Purpose |
|---|---|---|---|
| GET | `/api/v1/info` | — | `{ service, protocol, id, name, platform, appVersion, fingerprint }` |
| POST | `/api/v1/pair` | — | `{ code, name, fingerprint, platform? }` → `201 { token, clientId, device }`. Code: 8 chars, 5 min, single use, 5 tries. `platform`: `web` (default) or `android`, `windows`, `chromeos`. |
| GET | `/api/v1/device` | ✓ | `Device` record (+ `uptimeMs`) with this client's `permissions` |
| GET | `/api/v1/folders` | ✓ | `SharedFolder[]` with web access on |
| GET | `/api/v1/fs/list?folder&path` | files.read | `FileEntry[]`; `id` = `folderId:/path` |
| POST | `/api/v1/fs/ticket` | files.read | `{ folder, path }` → `{ url }`: download link valid 60 s, on the same listener (http loopback or https LAN) |
| GET | `/api/v1/fs/download?ticket` | ticket | File bytes; supports `Range` (206) for resume |
| PUT | `/api/v1/fs/upload?folder&path&name&sha256[&overwrite=1]` | files.write | Raw body streamed to `<name>.cloudax-part`, SHA-256 checked (422 on mismatch), then renamed. 409 if it exists. |
| POST | `/api/v1/fs/mkdir` | files.write | `{ folder, path, name }` |
| POST | `/api/v1/fs/rename` | files.write | `{ folder, path, name }` |
| POST | `/api/v1/fs/move` | files.write | `{ folder, path, target }` |
| POST | `/api/v1/fs/delete` | files.delete | `{ folder, path }` → Recycle Bin |
| GET | `/api/v1/peers` | ✓ | Devices seen by LAN discovery |
| POST | `/api/v1/unpair` | ✓ | Client removes its own pairing |

Errors: `{ "error": "<human readable>" }` with 400/401/403/404/409/413/422/423/507.

### 6.1 Android agent

The Android app serves the same routes on `https://<phone-ip>:47102` while **Share** is on and the app is open.
Its certificate is the Android Keystore identity key's own certificate, so the pinned fingerprint is the phone's.
Differences: `fs/move` returns 501; `fs/delete` is permanent (no recycle bin); folders are picked through the
Storage Access Framework and their `path` is a display label.

### 6.2 ChromeOS / Linux agent

The ChromeOS app (Python) serves the same routes on port 47102 while sharing is on, with a self-signed certificate
over its EC P-256 identity key. `fs/delete` moves to the freedesktop Trash; `fs/move` is supported. Inside ChromeOS
the port must be forwarded (Settings → Linux → Port forwarding) for other devices to reach it.

## 7. LAN discovery (implemented in the Windows, Android and ChromeOS apps)

UDP multicast group `239.255.67.88`, port `47101`, TTL 1. Every 5 s each device sends:

```json
{ "cloudax": 1, "id": "dev-…", "name": "…", "platform": "windows", "appVersion": "0.1.0", "fingerprint": "…", "port": 47100, "tlsPort": 47102 }
```

`tlsPort` is `0` when the device does not accept LAN connections. The Android app announces itself the same way
(`platform: "android"`, ports 0) so PCs list it under Nearby devices.

Peers not heard from for 20 s are dropped. An announcement is information only; it never grants access.
