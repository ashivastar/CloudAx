"use client";

import Link from "next/link";
import { useMemo } from "react";
import { useStore } from "@/lib/store";
import { DeviceCard } from "@/components/DeviceCard";
import { TransferRow } from "@/components/TransferRow";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PageHeader, SyncBadge } from "@/components/ui";
import { ago } from "@/lib/format";

export default function Dashboard() {
  const devices = useStore((s) => s.devices);
  const transfers = useStore((s) => s.transfers);
  const sync = useStore((s) => s.sync);
  const session = useStore((s) => s.session);

  const stats = useMemo(() => {
    const online = devices.filter((d) => d.presence !== "offline").length;
    const direct = devices.filter((d) => d.presence !== "offline" && d.path !== "relay" && d.path !== "none").length;
    const active = transfers.filter((t) => t.state === "active" || t.state === "hashing").length;
    const syncIssues = sync.filter((j) => j.state === "conflict" || j.state === "error").length;
    const pending = devices.filter((d) => !d.authorized);
    return { online, direct, active, syncIssues, pending };
  }, [devices, transfers, sync]);

  const recent = transfers.slice(0, 4);
  const hello = session?.user.name.split(" ")[0] ?? "there";

  return (
    <>
      <PageHeader title={`Hello, ${hello}`} sub="Your private network at a glance.">
        <Link href="/pair" className="btn">
          <Icon name="plus" size={16} /> Pair device
        </Link>
        <Link href="/files" className="btn primary">
          <Icon name="upload" size={16} /> Send files
        </Link>
      </PageHeader>

      <div className="stack">
        {stats.pending.length > 0 && (
          <Callout tone="warn">
            <b>{stats.pending.map((d) => d.name).join(", ")}</b> paired but has no access yet.{" "}
            <Link href={`/devices/${stats.pending[0].id}`} style={{ textDecoration: "underline" }}>Verify and authorize</Link>
          </Callout>
        )}

        <div className="grid grid-4">
          <Stat icon="devices" label="Devices online" value={`${stats.online}/${devices.length}`} sub={`${stats.direct} on a direct path`} />
          <Stat icon="transfer" label="Active transfers" value={String(stats.active)} sub={`${transfers.filter((t) => t.state === "done").length} completed`} />
          <Stat icon="sync" label="Sync jobs" value={String(sync.length)} sub={stats.syncIssues ? `${stats.syncIssues} need attention` : "All healthy"} warn={stats.syncIssues > 0} />
          <Stat icon="shield" label="Encryption" value="E2E" sub="Device keys · TLS to server" />
        </div>

        <section>
          <div className="card-head">
            <h2>Devices</h2>
            <Link href="/devices" className="small muted">View all</Link>
          </div>
          {devices.length === 0 ? (
            <div className="card">
              <Empty icon="devices" title="No devices yet">
                <p>Install CloudAx on your PC, phone or Chromebox, then pair it here.</p>
                <Link href="/pair" className="btn primary">Pair a device</Link>
              </Empty>
            </div>
          ) : (
            <div className="grid grid-3">
              {devices.map((d) => <DeviceCard key={d.id} device={d} />)}
            </div>
          )}
        </section>

        <div className="grid grid-2">
          <section className="card">
            <div className="card-head">
              <h2>Recent transfers</h2>
              <Link href="/transfers" className="small muted">All transfers</Link>
            </div>
            {recent.length === 0 ? (
              <Empty icon="transfer" title="No transfers yet">
                <p className="small">Upload files to a device from the Files page.</p>
              </Empty>
            ) : (
              recent.map((t) => <TransferRow key={t.id} t={t} device={devices.find((d) => d.id === t.deviceId)} compact />)
            )}
          </section>
          <section className="card">
            <div className="card-head">
              <h2>Sync</h2>
              <Link href="/sync" className="small muted">Details</Link>
            </div>
            {sync.map((j) => (
              <div key={j.id} className="row" style={{ padding: "10px 0", borderBottom: "1px solid var(--line)" }}>
                <Icon name="sync" size={16} className={j.state === "syncing" ? "spin" : ""} />
                <div className="grow">
                  <div style={{ fontWeight: 600 }}>{j.name}</div>
                  <div className="small faint">Last sync {ago(j.lastSync)}</div>
                </div>
                <SyncBadge state={j.state} />
              </div>
            ))}
          </section>
        </div>
      </div>
    </>
  );
}

function Stat({ icon, label, value, sub, warn }: { icon: Parameters<typeof Icon>[0]["name"]; label: string; value: string; sub: string; warn?: boolean }) {
  return (
    <div className="card stat">
      <div className="label"><Icon name={icon} size={15} /> {label}</div>
      <div className="value">{value}</div>
      <div className="sub" style={warn ? { color: "var(--warn)" } : undefined}>{sub}</div>
    </div>
  );
}
