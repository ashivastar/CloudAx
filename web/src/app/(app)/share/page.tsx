"use client";

import Link from "next/link";
import { useStore } from "@/lib/store";
import { shareActions, useShares } from "@/lib/shares";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PageHeader, Switch, useToast } from "@/components/ui";
import { ago } from "@/lib/format";

export default function SharePage() {
  const toast = useToast();
  const loaded = useShares((s) => s.loaded);
  const supported = useShares((s) => s.supported);
  const shares = useShares((s) => s.shares);
  const hubs = useShares((s) => s.hubs);
  const activity = useShares((s) => s.activity);
  const links = useStore((s) => s.links);
  const pcs = links.filter((l) => l.lastDevice?.platform === "windows");
  const waiting = shares.filter((s) => s.permission !== "granted");

  const run = async (fn: () => Promise<unknown>, ok?: string) => {
    try {
      await fn();
      if (ok) toast(ok);
    } catch (e) {
      toast((e as Error).message, true);
    }
  };

  return (
    <>
      <PageHeader
        title="Share from this browser"
        sub="Share folders of this computer (for example a Chromebox) with your phone and PC. They stay shared while this CloudAx tab is open."
      >
        {supported && (
          <button
            className="btn primary"
            onClick={() =>
              run(async () => {
                const n = await shareActions.add();
                if (n) toast(`Sharing "${n}"`);
              })
            }
          >
            <Icon name="folderPlus" size={16} /> Share a folder
          </button>
        )}
      </PageHeader>

      <div className="stack" style={{ maxWidth: 860 }}>
        {loaded && !supported && (
          <Callout tone="warn">
            This browser can&apos;t share folders. Use Chrome or Edge on a computer (Chromebook, Chromebox, Windows, Mac or Linux).
          </Callout>
        )}

        {supported && pcs.length === 0 && (
          <Callout tone="warn">
            Sharing goes to the PCs and phones this browser is paired with. <Link href="/pair/#send">Pair this browser with your PC or phone</Link> first; they then see
            these folders (a phone needs CloudAx open with Share on).
          </Callout>
        )}

        {waiting.length > 0 && (
          <Callout>
            <div className="row wrap">
              <span className="grow">
                Chrome needs your OK again to share {waiting.length === 1 ? `"${waiting[0].name}"` : `${waiting.length} folders`} (it asks
                after the browser restarts).
              </span>
              <button className="btn primary" onClick={() => run(() => shareActions.resume())}>
                <Icon name="play" size={15} /> Resume sharing
              </button>
            </div>
          </Callout>
        )}

        <section className="card">
          <div className="card-head">
            <h2>Shared folders</h2>
            <span className="small faint">{shares.length} folder{shares.length === 1 ? "" : "s"}</span>
          </div>
          {loaded && shares.length === 0 && (
            <Empty icon="folder" title="Nothing shared yet">
              {supported ? "Pick a folder; your phone and PC can then browse it, download from it and save files into it." : null}
            </Empty>
          )}
          {shares.map((s) => (
            <div key={s.id} className="row wrap" style={{ padding: "12px 0", borderTop: "1px solid var(--line)" }}>
              <Icon name="folder" size={22} style={{ color: "var(--accent-2)" }} />
              <div className="grow">
                <div style={{ fontWeight: 600 }}>{s.name}</div>
                <div className="small faint">
                  {s.permission === "granted" ? (s.readOnly ? "Shared · others can only view and download" : "Shared · others can add, change and delete files") : "Paused · needs your OK"}
                </div>
              </div>
              <span className="small faint">Read-only</span>
              <Switch label={`Read-only for ${s.name}`} checked={s.readOnly} onChange={(v) => run(() => shareActions.setReadOnly(s.id, v))} />
              {s.permission !== "granted" && (
                <button className="btn" onClick={() => run(() => shareActions.resume(s.id))}>Resume</button>
              )}
              <button
                className="btn ghost icon"
                aria-label={`Stop sharing ${s.name}`}
                title="Stop sharing"
                onClick={() => confirm(`Stop sharing "${s.name}"?\n\nThe folder and its files stay on this computer.`) && run(() => shareActions.remove(s.id), `Stopped sharing "${s.name}"`)}
              >
                <Icon name="x" size={16} />
              </button>
            </div>
          ))}
        </section>

        {pcs.length > 0 && (
          <section className="card">
            <div className="card-head"><h2>Shared through</h2></div>
            {pcs.map((l) => {
              const h = hubs[l.deviceId];
              const state = h?.state ?? "connecting";
              return (
                <div key={l.deviceId} className="row wrap" style={{ padding: "8px 0" }}>
                  <Icon name="windows" size={18} />
                  <div className="grow">
                    <div style={{ fontWeight: 600 }}>{l.lastDevice.name}</div>
                    {h?.error && <div className="small faint">{h.error}</div>}
                  </div>
                  <span className={`badge ${state === "online" ? "ok" : state === "connecting" ? "" : "bad"}`}>
                    {state === "online" ? "Connected" : state === "connecting" ? "Connecting…" : state === "unsupported" ? "Needs update" : "Offline"}
                  </span>
                </div>
              );
            })}
            <p className="small faint" style={{ marginBottom: 0 }}>
              A phone paired straight with this browser shows them under Devices → Browsers sharing with this phone; phones paired only with a PC see them there as “{"<browser>"} · folder”. Folders shared by your phone and PC are in{" "}
              <Link href="/files">Files</Link>.
            </p>
          </section>
        )}

        {activity.length > 0 && (
          <section className="card">
            <div className="card-head"><h2>Recent activity</h2></div>
            {activity.map((a) => (
              <div key={a.id} className="row" style={{ padding: "4px 0" }}>
                <Icon name={a.ok ? "check" : "alert"} size={14} style={{ color: a.ok ? "var(--ok)" : "var(--bad)" }} />
                <span className="grow small">{a.text}</span>
                <span className="small faint">{ago(a.time)}</span>
              </div>
            ))}
          </section>
        )}
      </div>
    </>
  );
}
