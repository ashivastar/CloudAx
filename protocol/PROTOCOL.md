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
