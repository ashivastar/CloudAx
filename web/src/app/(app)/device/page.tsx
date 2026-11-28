"use client";

import Link from "next/link";
import { useRouter, useSearchParams } from "next/navigation";
import { Suspense, useMemo } from "react";
import { actions, useStore } from "@/lib/store";
import { ALL_PERMISSIONS } from "@/lib/protocol";
import { ago, PATH_LABEL, PLATFORM_LABEL } from "@/lib/format";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PathBadge, PlatformIcon, PresenceBadge, Quality, useAction } from "@/components/ui";

export default function DevicePage() {
  return (
    <Suspense fallback={null}>
      <DeviceDetail />
    </Suspense>
  );
}

function DeviceDetail() {
  const id = useSearchParams().get("id") ?? "";
  const router = useRouter();
  const run = useAction();
  const devices = useStore((s) => s.devices);
  const allFolders = useStore((s) => s.folders);
  const errors = useStore((s) => s.deviceErrors);
  const links = useStore((s) => s.links);
  const d = devices.find((x) => x.id === id);
  const link = links.find((l) => l.deviceId === id);
  const folders = useMemo(() => allFolders.filter((f) => f.deviceId === id), [allFolders, id]);

  if (!d) {
    return (
      <div className="card">
        <Empty icon="devices" title="Device not found">
          <p>It may have been removed from this browser.</p>
          <Link href="/devices" className="btn">Back to devices</Link>
        </Empty>
      </div>
    );
  }

  function forget() {
    if (confirm(`Remove ${d!.name} from this browser?\n\nThis browser's access is revoked on the device too (if it's reachable). You can pair again any time.`)) {
      run(async () => {
        await actions.forgetDevice(d!.id);
        router.replace("/devices");
      });
    }
  }

  const err = errors[d.id];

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
              {d.authorized ? <span className="badge ok"><Icon name="shield" size={12} /> Paired</span> : <span className="badge bad">Access revoked</span>}
            </div>
          </div>
        </div>
        <div className="row wrap">
          <button className="btn" onClick={() => actions.refresh()}><Icon name="refresh" size={15} /> Refresh</button>
          {d.authorized && <Link href={`/files?device=${d.id}`} className="btn primary"><Icon name="folder" size={15} /> Browse files</Link>}
        </div>
      </div>

      <div className="stack">
        {err && <Callout tone={d.authorized ? "warn" : "bad"}>{err}</Callout>}

        <div className="grid grid-2">
          <section className="card">
            <div className="card-head"><h2>Connection</h2><Quality value={d.quality} presence={d.presence} /></div>
            <dl className="kv" style={{ margin: 0 }}>
              <dt>Status</dt><dd>{d.presence === "offline" ? `Offline · last seen ${ago(d.lastSeen)}` : "Online"}</dd>
              <dt>Path</dt><dd>{d.presence === "offline" ? "—" : PATH_LABEL[d.path]}</dd>
              <dt>Response time</dt><dd>{d.latencyMs != null ? `${d.latencyMs} ms` : "—"}</dd>
              <dt>Local IP</dt><dd className="mono">{d.localIp ?? "—"}</dd>
              <dt>Agent</dt><dd className="mono">{link?.agentUrl ?? "—"}</dd>
            </dl>
          </section>
          <section className="card">
            <div className="card-head"><h2>Device</h2></div>
            <dl className="kv" style={{ margin: 0 }}>
              <dt>Platform</dt><dd>{PLATFORM_LABEL[d.platform]}</dd>
              <dt>Operating system</dt><dd title={d.os}>{d.os}</dd>
              <dt>CloudAx version</dt><dd>{d.appVersion}</dd>
              <dt>Paired</dt><dd>{ago(link?.pairedAt ?? d.pairedAt)}</dd>
            </dl>
            <div className="field" style={{ marginTop: 14 }}>
              <label>Key fingerprint (SHA-256)</label>
              <div className="fingerprint">{d.fingerprint}</div>
              <span className="small faint">Should match the fingerprint on the device&apos;s Overview page.</span>
            </div>
          </section>
        </div>

        <section className="card">
          <div className="card-head">
            <div>
              <h2>What this browser may do</h2>
              <div className="small faint">Set on the device: CloudAx app → Connected apps. A browser can never raise its own permissions.</div>
            </div>
          </div>
          {ALL_PERMISSIONS.filter((p) => p.key !== "sync.view").map((p) => {
            const on = d.permissions.includes(p.key);
            return (
              <div key={p.key} className="perm-row">
                <div className="grow">
                  <div style={{ fontWeight: 600 }}>{p.label}</div>
                  <div className="small faint">{p.hint}</div>
                </div>
                <span className={`badge ${on ? "ok" : ""}`}>{on ? <><Icon name="check" size={12} /> Allowed</> : "Not allowed"}</span>
              </div>
            );
          })}
        </section>

        <section className="card">
          <div className="card-head">
            <div>
              <h2>Shared folders</h2>
              <div className="small faint">Folders this device shares with the web. Add or remove them in the CloudAx app on {d.name}.</div>
            </div>
          </div>
          {folders.length === 0 ? (
            <Empty icon="folder" title="No folders shared with the web">Open CloudAx on {d.name} → Shared folders → Add folder.</Empty>
          ) : (
            folders.map((f) => (
              <div key={f.id} className="perm-row">
                <Icon name="folder" size={18} className="faint" />
                <div className="grow">
                  <div style={{ fontWeight: 600 }}>{f.name} {f.readOnly && <span className="badge" style={{ marginLeft: 6 }}>Read-only</span>}</div>
                  <div className="small faint mono ellipsis">{f.path}</div>
                </div>
                <Link href={`/files?device=${d.id}&folder=${f.id}`} className="btn sm">Open</Link>
              </div>
            ))
          )}
        </section>

        <section className="card" style={{ borderColor: "var(--bad-soft)" }}>
          <div className="row wrap">
            <div className="grow">
              <h2 style={{ fontSize: 15 }}>Remove device</h2>
              <div className="small faint">Forgets this device in this browser and revokes the browser&apos;s access on it.</div>
            </div>
            <button className="btn danger" onClick={forget}><Icon name="trash" size={15} /> Remove</button>
          </div>
        </section>
      </div>
    </>
  );
}
