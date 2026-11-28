"use client";

import type { Device, Transfer } from "@/lib/protocol";
import { actions } from "@/lib/store";
import { bytes, eta } from "@/lib/format";
import { Icon } from "./Icon";
import { Progress } from "./ui";

const STATE_LABEL: Record<Transfer["state"], string> = {
  queued: "Queued",
  hashing: "Hashing (SHA-256)…",
  active: "Uploading",
  paused: "Paused",
  done: "Completed",
  failed: "Failed",
  canceled: "Canceled",
};

export function TransferRow({ t, device, compact }: { t: Transfer; device?: Device; compact?: boolean }) {
  const pct = t.size ? t.transferred / t.size : t.state === "done" ? 1 : 0;
  const tone = t.state === "done" ? "ok" : t.state === "failed" || t.state === "canceled" ? "bad" : undefined;
  const live = t.state === "active" || t.state === "hashing" || t.state === "queued";
  const label =
    t.state === "done" && t.direction === "download" ? "Sent to browser downloads" : t.state === "active" && t.bytesPerSec > 0
      ? `${bytes(t.bytesPerSec)}/s · ${eta(t.size - t.transferred, t.bytesPerSec)}`
      : STATE_LABEL[t.state];

  return (
    <div className="row" style={{ padding: "12px 0", borderBottom: "1px solid var(--line)", alignItems: "flex-start" }}>
      <div className="device-icon" style={{ width: 34, height: 34, borderRadius: 9 }}>
        <Icon name={t.direction === "upload" ? "upload" : "download"} size={16} />
      </div>
      <div className="grow">
        <div className="row" style={{ justifyContent: "space-between" }}>
          <div className="ellipsis" style={{ fontWeight: 600 }}>{t.fileName}</div>
          <div className="small faint" style={{ whiteSpace: "nowrap" }}>{label}</div>
        </div>
        <div className="small faint ellipsis" style={{ marginBottom: 6 }}>
          {t.direction === "upload" ? "To" : "From"} {device?.name ?? "removed device"} · {t.direction === "upload" ? `${bytes(t.transferred)} of ` : ""}
          {bytes(t.size)}
        </div>
        {t.direction === "upload" && <Progress value={pct} tone={tone} />}
        {t.error && <div className="small" style={{ color: "var(--bad)", marginTop: 6 }}>{t.error}</div>}
        {!compact && t.sha256 && t.state === "done" && (
          <div className="small faint mono ellipsis" style={{ marginTop: 6 }} title={t.sha256}>
            <Icon name="check" size={12} style={{ color: "var(--ok)", verticalAlign: -2 }} /> Verified on device · SHA-256 {t.sha256.slice(0, 24)}…
          </div>
        )}
      </div>
      {!compact && live && (
        <button className="btn ghost icon sm" aria-label="Cancel" title="Cancel" onClick={() => actions.cancelTransfer(t.id)}>
          <Icon name="x" size={15} />
        </button>
      )}
    </div>
  );
}
