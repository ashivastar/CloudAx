# CloudAx architecture (overview)

```
  Windows app ─┐                          ┌─ connect.axaption.com  (auth, devices, web API)
  Android app ─┼── HTTPS / WSS (metadata) ┼─ signal.axaption.com   (offers, candidates, presence)
  ChromeOS app ┤                          └─ relay.axaption.com    (encrypted fallback only)
  Web panel ───┘
        │
        └──── data: direct peer-to-peer whenever possible
              LAN  →  IPv6 direct  →  IPv4 / hole punching  →  relay (E2E encrypted)
```

- The server handles identity, presence and connection negotiation. It never needs file contents.
- Native apps: shared Rust core (identity, discovery, WireGuard/QUIC, transfer, sync). Platform code is thin.
- Web panel: control plane + light file access via WebRTC to a running native app. See README for the split.

## Web panel internals (`web/`)

| File | Role |
|---|---|
| `src/lib/protocol.ts` | Shared record types (mirror of `protocol/PROTOCOL.md`) |
| `src/lib/identity.ts` | WebCrypto device key, fingerprint, challenge signing |
| `src/lib/store.ts` | App state + **demo backend** (swap for the real client) |
| `src/app/(app)/*` | Pages: dashboard, devices, files, transfers, sync, pair, diagnostics, settings |
| `src/components/*` | UI kit, device card, transfer row, icons |

## Hosting note (zero-cost target)

Server and relay are planned to run on owned hardware (Windows PC or Chromebox) at home.
This needs a publicly reachable address: a public IPv4 with port forwarding, or IPv6.
Under ISP CGNAT with no IPv6, a self-hosted relay at home is not reachable from outside and some
paid or third-party reachability would be needed — to be measured with the Diagnostics test before deciding.
