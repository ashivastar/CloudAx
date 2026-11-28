"use client";

import Link from "next/link";
import { useMemo, useState } from "react";
import { useStore } from "@/lib/store";
import { DeviceCard } from "@/components/DeviceCard";
import { Icon } from "@/components/Icon";
import { Empty, PageHeader } from "@/components/ui";

type Filter = "all" | "online" | "offline" | "pending";

export default function DevicesPage() {
  const devices = useStore((s) => s.devices);
  const [filter, setFilter] = useState<Filter>("all");
  const shown = useMemo(
    () =>
      devices.filter((d) =>
        filter === "all" ? true : filter === "pending" ? !d.authorized : filter === "online" ? d.presence !== "offline" : d.presence === "offline",
      ),
    [devices, filter],
  );
  const count = (f: Filter) =>
    devices.filter((d) => (f === "all" ? true : f === "pending" ? !d.authorized : f === "online" ? d.presence !== "offline" : d.presence === "offline")).length;

  return (
    <>
      <PageHeader title="Devices" sub="Every device paired with your CloudAx network.">
        <Link href="/pair/#send" className="btn primary"><Icon name="plus" size={16} /> Pair device</Link>
      </PageHeader>
      <div className="tabs" role="tablist" style={{ marginBottom: 16 }}>
        {(["all", "online", "offline", "pending"] as Filter[]).map((f) => (
          <button key={f} role="tab" aria-selected={filter === f} className={filter === f ? "on" : ""} onClick={() => setFilter(f)}>
            {f === "pending" ? "Revoked" : f[0].toUpperCase() + f.slice(1)}
            <span className="faint">{count(f)}</span>
          </button>
        ))}
      </div>
      {shown.length === 0 ? (
        <div className="card"><Empty icon="devices" title={devices.length ? "Nothing here" : "No devices paired yet"}>{devices.length ? "No devices match this filter." : "Pair this browser with the CloudAx app on your PC."}</Empty></div>
      ) : (
        <div className="grid grid-3">{shown.map((d) => <DeviceCard key={d.id} device={d} />)}</div>
      )}
    </>
  );
}
