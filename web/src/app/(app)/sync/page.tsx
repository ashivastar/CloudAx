"use client";

import { actions, useStore } from "@/lib/store";
import { ago } from "@/lib/format";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PageHeader, Progress, SyncBadge, useAction } from "@/components/ui";

export default function SyncPage() {
  const sync = useStore((s) => s.sync);
  const devices = useStore((s) => s.devices);
  const run = useAction();

  return (
    <>
      <PageHeader title="Folder sync" sub="Status of folders kept in sync between your devices." />
      <div className="stack">
        <Callout>
          The sync engine runs inside the CloudAx native apps (change detection, incremental transfer, versioning). The web panel
          shows status and lets you pause, retry or resolve conflicts. New sync pairs are created from a native app.
        </Callout>
        {sync.length === 0 ? (
          <div className="card"><Empty icon="sync" title="No sync jobs">Create one from the CloudAx app on your PC or phone.</Empty></div>
        ) : (
          sync.map((j) => {
            const names = j.deviceIds.map((id) => devices.find((d) => d.id === id));
            const done = j.totalFiles ? (j.totalFiles - j.pendingFiles) / j.totalFiles : 1;
            return (
              <section key={j.id} className="card">
                <div className="row wrap" style={{ alignItems: "flex-start" }}>
                  <div className="device-icon"><Icon name="sync" size={20} className={j.state === "syncing" ? "spin" : ""} /></div>
                  <div className="grow">
                    <div className="row wrap"><h2 style={{ fontSize: 15 }}>{j.name}</h2><SyncBadge state={j.state} /></div>
                    <div className="small faint" style={{ marginTop: 2 }}>
                      <span className="mono">{j.folderPath}</span> ·{" "}
                      {names.map((d, i) => (
                        <span key={i}>
                          {i > 0 && " ↔ "}
                          <span className={`dot ${d?.presence ?? "offline"}`} style={{ marginRight: 4 }} />
                          {d?.name ?? "removed"}
                        </span>
                      ))}
                    </div>
                  </div>
                  <div className="row">
                    {j.state === "conflict" && (
                      <button className="btn" onClick={() => actions.resolveConflictsKeepBoth(j.id)}>Keep both versions</button>
                    )}
                    {j.state === "error" && (
                      <button className="btn" onClick={() => run(() => actions.retrySync(j.id))}><Icon name="refresh" size={15} /> Retry</button>
                    )}
                    <button className="btn ghost" onClick={() => actions.toggleSyncPause(j.id)}>
                      <Icon name={j.state === "paused" ? "play" : "pause"} size={15} /> {j.state === "paused" ? "Resume" : "Pause"}
                    </button>
                  </div>
                </div>
                <div style={{ marginTop: 14 }}>
                  <Progress value={done} tone={j.state === "error" ? "bad" : j.state === "conflict" || j.state === "paused" ? "paused" : "ok"} />
                  <div className="row wrap small faint" style={{ marginTop: 8, gap: 18 }}>
                    <span>{j.totalFiles.toLocaleString()} files</span>
                    <span>{j.pendingFiles} pending</span>
                    {j.conflicts > 0 && <span style={{ color: "var(--warn)" }}>{j.conflicts} conflicts</span>}
                    <span>Last sync {ago(j.lastSync)}</span>
                  </div>
                  {j.state === "error" && (
                    <div className="small" style={{ color: "var(--bad)", marginTop: 6 }}>
                      {names.filter((d) => d?.presence === "offline").map((d) => d!.name).join(", ") || "A device"} is unreachable.
                    </div>
                  )}
                </div>
              </section>
            );
          })
        )}
      </div>
    </>
  );
}
