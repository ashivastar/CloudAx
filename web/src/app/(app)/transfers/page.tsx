"use client";

import Link from "next/link";
import { useMemo } from "react";
import { actions, useStore } from "@/lib/store";
import { TransferRow } from "@/components/TransferRow";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PageHeader } from "@/components/ui";
import { bytes } from "@/lib/format";

export default function TransfersPage() {
  const transfers = useStore((s) => s.transfers);
  const devices = useStore((s) => s.devices);
  const [running, finished] = useMemo(() => {
    const live = ["active", "hashing", "paused", "queued"];
    return [transfers.filter((t) => live.includes(t.state)), transfers.filter((t) => !live.includes(t.state))];
  }, [transfers]);
  const total = finished.filter((t) => t.state === "done").reduce((a, t) => a + t.size, 0);

  return (
    <>
      <PageHeader title="Transfers" sub="Uploads and downloads between this browser and your devices.">
        <button className="btn" onClick={actions.clearFinishedTransfers} disabled={finished.length === 0}>Clear finished</button>
        <Link href="/files" className="btn primary"><Icon name="upload" size={16} /> New upload</Link>
      </PageHeader>
      <div className="stack">
        <Callout>
          Every upload is hashed (SHA-256) in your browser first; the device recomputes the hash while writing and rejects the file
          if they differ. Downloads go straight to your browser&apos;s download manager, which can resume them.
        </Callout>
        <section className="card">
          <div className="card-head"><h2>In progress</h2><span className="small faint">{running.length}</span></div>
          {running.length === 0 ? (
            <Empty icon="transfer" title="Nothing in progress" />
          ) : (
            running.map((t) => <TransferRow key={t.id} t={t} device={devices.find((d) => d.id === t.deviceId)} />)
          )}
        </section>
        <section className="card">
          <div className="card-head"><h2>History</h2><span className="small faint">{bytes(total)} transferred</span></div>
          {finished.length === 0 ? (
            <Empty icon="check" title="No finished transfers" />
          ) : (
            finished.map((t) => <TransferRow key={t.id} t={t} device={devices.find((d) => d.id === t.deviceId)} />)
          )}
        </section>
      </div>
    </>
  );
}
