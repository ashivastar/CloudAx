"use client";

import type { Device, Transfer } from "@/lib/protocol";
import { actions } from "@/lib/store";
import { bytes, eta, PATH_LABEL } from "@/lib/format";
import { Icon } from "./Icon";
import { Progress, useAction } from "./ui";

const STATE_LABEL: Record<Transfer["state"], string> = {
  queued: "Queued",
  hashing: "Verifying…",
  active: "Transferring",
  paused: "Paused",
  done: "Completed",
  failed: "Failed",
  canceled: "Canceled",
};

export function TransferRow({ t, device, compact }: { t: Transfer; device?: Device; compact?: boolean }) {
  const run = useAction();
  const pct = t.size ? t.transferred / t.size : t.state === "done" ? 1 : 0;
  const tone = t.state === "done" ? "ok" : t.state === "failed" || t.state === "canceled" ? "bad" : t.state === "paused" ? "paused" : undefined;
  const live = t.state === "active" || t.state === "hashing";

  return (
    <div className="row" style={{ padding: "12px 0", borderBottom: "1px solid var(--line)", alignItems: "flex-start" }}>
      <div className="device-icon" style={{ width: 34, height: 34, borderRadius: 9 }}>
        <Icon name={t.direction === "upload" ? "upload" : "download"} size={16} />
      </div>
      <div className="grow">
        <div className="row" style={{ justifyContent: "space-between" }}>
          <div className="ellipsis" style={{ fontWeight: 600 }}>{t.fileName}</div>
          <div className="small faint" style={{ whiteSpace: "nowrap" }}>
            {t.state === "active" ? `${bytes(t.bytesPerSec)}/s · ${eta(t.size - t.transferred, t.bytesPerSec)}` : STATE_LABEL[t.state]}
          </div>
        </div>
        <div className="small faint ellipsis" style={{ marginBottom: 6 }}>
          {t.direction === "upload" ? "To" : "From"} {device?.name ?? "removed device"} · {bytes(t.transferred)} of {bytes(t.size)}
          {!compact && ` · ${PATH_LABEL[t.path]}`}
        </div>
        <Progress value={pct} tone={tone} />
        {t.error && <div className="small" style={{ color: "var(--bad)", marginTop: 6 }}>{t.error}</div>}
        {!compact && t.sha256 && t.state === "done" && (
          <div className="small faint mono ellipsis" style={{ marginTop: 6 }} title={t.sha256}>
            <Icon name="check" size={12} style={{ color: "var(--ok)", verticalAlign: -2 }} /> SHA-256 {t.sha256.slice(0, 24)}…
          </div>
        )}
      </div>
      {!compact && (
        <div className="row" style={{ gap: 4 }}>
          {t.state === "active" && (
            <button className="btn ghost icon sm" aria-label="Pause" title="Pause" onClick={() => actions.pauseTransfer(t.id)}>
              <Icon name="pause" size={15} />
            </button>
          )}
          {(t.state === "paused" || t.state === "failed") && (
            <button className="btn ghost icon sm" aria-label="Resume" title="Resume" onClick={() => run(() => actions.resumeTransfer(t.id))}>
              <Icon name="play" size={15} />
            </button>
          )}
          {(live || t.state === "paused" || t.state === "queued") && (
            <button className="btn ghost icon sm" aria-label="Cancel" title="Cancel" onClick={() => actions.cancelTransfer(t.id)}>
              <Icon name="x" size={15} />
            </button>
          )}
        </div>
      )}
    </div>
  );
}
