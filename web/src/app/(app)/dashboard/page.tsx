"use client";

import Link from "next/link";
import { useMemo } from "react";
import { useStore } from "@/lib/store";
import { DeviceCard } from "@/components/DeviceCard";
import { TransferRow } from "@/components/TransferRow";
import { Icon } from "@/components/Icon";
import { Empty, PageHeader } from "@/components/ui";
import { bytes } from "@/lib/format";

export default function Dashboard() {
  const devices = useStore((s) => s.devices);
  const transfers = useStore((s) => s.transfers);
  const folders = useStore((s) => s.folders);

  const stats = useMemo(() => {
    const online = devices.filter((d) => d.presence !== "offline").length;
    const active = transfers.filter((t) => t.state === "active" || t.state === "hashing").length;
    const sent = transfers.filter((t) => t.state === "done").reduce((a, t) => a + t.size, 0);
    return { online, active, sent };
  }, [devices, transfers]);

  if (devices.length === 0) {
    return (
      <>
        <PageHeader title="Welcome to CloudAx" sub="Connect this browser to your devices to get started." />
        <div className="card">
          <Empty icon="pair" title="No devices paired yet">
            <ol className="muted" style={{ textAlign: "left", maxWidth: 520, margin: "8px auto 18px", lineHeight: 1.8 }}>
              <li>Install and open <b>CloudAx for Windows</b> on your PC.</li>
              <li>Tap <b>+</b> below → <b>Send pairing request</b>.</li>
              <li>Accept the request on the PC (CloudAx → Pair a device). Or use a pairing code instead.</li>
            </ol>
            <Link href="/pair/#send" className="btn primary lg"><Icon name="pair" size={18} /> Pair a device</Link>
          </Empty>
        </div>
      </>
    );
  }

  const recent = transfers.slice(0, 5);
  return (
    <>
      <PageHeader title="Dashboard" sub="Live status of your paired devices.">
        <Link href="/pair/#receive" className="btn"><Icon name="plus" size={16} /> Pair device</Link>
        <Link href="/files" className="btn primary"><Icon name="folder" size={16} /> Open files</Link>
      </PageHeader>

      <div className="stack">
        <div className="grid grid-4">
          <Stat icon="devices" label="Devices online" value={`${stats.online}/${devices.length}`} sub="Checked every 5 seconds" />
          <Stat icon="folder" label="Shared folders" value={String(folders.length)} sub="Shared with this browser" />
          <Stat icon="transfer" label="Active transfers" value={String(stats.active)} sub={`${bytes(stats.sent)} moved so far`} />
          <Stat icon="lock" label="Connection" value="Local" sub="127.0.0.1 · never leaves this PC" />
        </div>

        <section>
          <div className="card-head">
            <h2>Devices</h2>
            <Link href="/devices" className="small muted">View all</Link>
          </div>
          <div className="grid grid-3">{devices.map((d) => <DeviceCard key={d.id} device={d} />)}</div>
        </section>

        <section className="card">
          <div className="card-head">
            <h2>Recent transfers</h2>
            <Link href="/transfers" className="small muted">All transfers</Link>
          </div>
          {recent.length === 0 ? (
            <Empty icon="transfer" title="No transfers yet">
              <p className="small">Upload or download files from the Files page.</p>
            </Empty>
          ) : (
            recent.map((t) => <TransferRow key={t.id} t={t} device={devices.find((d) => d.id === t.deviceId)} compact />)
          )}
        </section>
      </div>
    </>
  );
}

function Stat({ icon, label, value, sub }: { icon: Parameters<typeof Icon>[0]["name"]; label: string; value: string; sub: string }) {
  return (
    <div className="card stat">
      <div className="label"><Icon name={icon} size={15} /> {label}</div>
      <div className="value">{value}</div>
      <div className="sub">{sub}</div>
    </div>
  );
}
