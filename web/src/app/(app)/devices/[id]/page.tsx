"use client";

import Link from "next/link";
import { useParams, useRouter } from "next/navigation";
import { useMemo } from "react";
import { actions, useStore } from "@/lib/store";
import { ALL_PERMISSIONS } from "@/lib/protocol";
import { ago, PATH_LABEL, PLATFORM_LABEL } from "@/lib/format";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PathBadge, PlatformIcon, PresenceBadge, Quality, Switch, useAction } from "@/components/ui";

export default function DeviceDetail() {
  const { id } = useParams<{ id: string }>();
  const router = useRouter();
  const run = useAction();
  const devices = useStore((s) => s.devices);
  const allFolders = useStore((s) => s.folders);
  const d = devices.find((x) => x.id === id);
  const folders = useMemo(() => allFolders.filter((f) => f.deviceId === id), [allFolders, id]);

  if (!d) {
    return (
      <div className="card">
        <Empty icon="devices" title="Device not found">
          <p>It may have been revoked.</p>
          <Link href="/devices" className="btn">Back to devices</Link>
        </Empty>
      </div>
    );
  }

  function rename() {
    const name = prompt("Device name", d!.name);
    if (name != null && name !== d!.name) run(() => actions.renameDevice(d!.id, name), "Device renamed");
  }

  function revoke() {
    if (confirm(`Revoke ${d!.name}?\n\nIts key will no longer be trusted. It will have to be paired again to reconnect.`)) {
      actions.revokeDevice(d!.id);
      router.replace("/devices");
    }
  }

  function toggle(p: (typeof ALL_PERMISSIONS)[number], on: boolean) {
    if (p.dangerous && on && !confirm("Allow remote commands from this browser?\n\nThe device owner must ALSO approve this on the device itself. Only enable this if you need it.")) return;
    actions.setPermission(d!.id, p.key, on);
  }

  return (
    <>
      <Link href="/devices" className="small muted row" style={{ gap: 4, marginBottom: 14 }}>
        <Icon name="back" size={14} /> Devices
      </Link>
      <div className="page-head">
        <div className="row" style={{ gap: 14 }}>
          <PlatformIcon device={d} size={24} />
          <div>
            <h1>{d.name}</h1>
            <div className="row wrap" style={{ marginTop: 6 }}>
              <PresenceBadge presence={d.presence} />
              {d.presence !== "offline" && <PathBadge path={d.path} />}
              {d.authorized ? <span className="badge ok"><Icon name="shield" size={12} /> Authorized</span> : <span className="badge warn">Not authorized</span>}
            </div>
          </div>
        </div>
        <div className="row wrap">
          <button className="btn" onClick={rename}><Icon name="edit" size={15} /> Rename</button>
          {d.authorized && (
            <Link href={`/files?device=${d.id}`} className="btn primary"><Icon name="folder" size={15} /> Browse files</Link>
          )}
        </div>
      </div>

      <div className="stack">
        {!d.authorized && (
          <div className="card stack">
            <Callout tone="warn">
              <b>This device has no access yet.</b> Before authorizing, check that the fingerprint below matches the one shown in
              the CloudAx app on that device (Settings → This device). If it doesn&apos;t match, revoke it.
            </Callout>
            <div className="fingerprint">{d.fingerprint}</div>
            <div className="row">
              <button className="btn primary" onClick={() => actions.authorizeDevice(d.id)}><Icon name="check" size={15} /> Fingerprint matches — authorize</button>
              <button className="btn danger" onClick={revoke}>Doesn&apos;t match — revoke</button>
            </div>
          </div>
        )}

        <div className="grid grid-2">
          <section className="card">
            <div className="card-head"><h2>Connection</h2><Quality value={d.quality} presence={d.presence} /></div>
            <dl className="kv" style={{ margin: 0 }}>
              <dt>Status</dt><dd>{d.presence === "offline" ? `Offline · last seen ${ago(d.lastSeen)}` : "Online"}</dd>
              <dt>Path</dt><dd>{d.presence === "offline" ? "—" : PATH_LABEL[d.path]}</dd>
              <dt>Latency</dt><dd>{d.latencyMs != null && d.presence !== "offline" ? `${d.latencyMs} ms` : "—"}</dd>
              <dt>Quality</dt><dd>{d.presence === "offline" ? "—" : `${d.quality}/100`}</dd>
              <dt>Local IP</dt><dd className="mono">{d.localIp ?? "—"}</dd>
              <dt>Public endpoint</dt><dd className="mono">{d.publicEndpoint ?? "—"}</dd>
            </dl>
            {d.path === "relay" && d.presence !== "offline" && (
              <p className="small faint" style={{ marginBottom: 0 }}>
                A direct path couldn&apos;t be opened (likely CGNAT on one side). Traffic goes through relay.axaption.com, still
                end-to-end encrypted — the relay can&apos;t read it.
              </p>
            )}
          </section>
          <section className="card">
            <div className="card-head"><h2>Device</h2></div>
            <dl className="kv" style={{ margin: 0 }}>
              <dt>Platform</dt><dd>{PLATFORM_LABEL[d.platform]}</dd>
              <dt>Operating system</dt><dd>{d.os}</dd>
              <dt>CloudAx version</dt><dd>{d.appVersion}</dd>
              <dt>Paired</dt><dd>{ago(d.pairedAt)}</dd>
              <dt>Device ID</dt><dd className="mono">{d.id}</dd>
            </dl>
            <div className="field" style={{ marginTop: 14 }}>
              <label>Key fingerprint (SHA-256)</label>
              <div className="fingerprint">{d.fingerprint}</div>
            </div>
          </section>
        </div>

        {d.authorized && (
          <section className="card">
            <div className="card-head">
              <div>
                <h2>Web access permissions</h2>
                <div className="small faint">What this browser is allowed to do on {d.name}. The device enforces these too.</div>
              </div>
            </div>
            {ALL_PERMISSIONS.map((p) => (
              <div key={p.key} className="perm-row">
                <div className="grow">
                  <div style={{ fontWeight: 600, color: p.dangerous ? "var(--bad)" : undefined }}>
                    {p.dangerous && <Icon name="terminal" size={14} style={{ verticalAlign: -2, marginRight: 6 }} />}
                    {p.label}
                  </div>
                  <div className="small faint">{p.hint}</div>
                </div>
                <Switch label={p.label} checked={d.permissions.includes(p.key)} onChange={(on) => toggle(p, on)} />
              </div>
            ))}
          </section>
        )}

        {d.authorized && (
          <section className="card">
            <div className="card-head">
              <div>
                <h2>Shared folders</h2>
                <div className="small faint">Only folders shared from the CloudAx app on the device appear here — never the whole disk.</div>
              </div>
            </div>
            {folders.length === 0 ? (
              <Empty icon="folder" title="No shared folders">Share a folder from the CloudAx app on {d.name}.</Empty>
            ) : (
              folders.map((f) => (
                <div key={f.id} className="perm-row">
                  <Icon name="folder" size={18} className="faint" />
                  <div className="grow">
                    <div style={{ fontWeight: 600 }}>{f.name} {f.readOnly && <span className="badge" style={{ marginLeft: 6 }}>Read-only</span>}</div>
                    <div className="small faint mono ellipsis">{f.path}</div>
                  </div>
                  <span className="small muted hide-sm">Web access</span>
                  <Switch label={`Web access for ${f.name}`} checked={f.webAccess} onChange={(on) => actions.setWebAccess(f.id, on)} />
                </div>
              ))
            )}
          </section>
        )}

        <section className="card" style={{ borderColor: "var(--bad-soft)" }}>
          <div className="row wrap">
            <div className="grow">
              <h2 style={{ fontSize: 15 }}>Revoke device</h2>
              <div className="small faint">Removes trust in this device&apos;s key. It will need to be paired again.</div>
            </div>
            <button className="btn danger" onClick={revoke}><Icon name="trash" size={15} /> Revoke</button>
          </div>
        </section>
      </div>
    </>
  );
}
