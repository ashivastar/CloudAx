"use client";

import { useEffect, useState } from "react";
import { useRouter } from "next/navigation";
import { actions, useStore, type Theme } from "@/lib/store";
import { getWebIdentity, resetWebIdentity, type WebIdentity } from "@/lib/identity";
import { Icon } from "@/components/Icon";
import { PageHeader, useToast } from "@/components/ui";

export default function SettingsPage() {
  const router = useRouter();
  const toast = useToast();
  const theme = useStore((s) => s.theme);
  const session = useStore((s) => s.session);
  const [me, setMe] = useState<WebIdentity | null>(null);
  const [perm, setPerm] = useState<string>("default");

  useEffect(() => {
    getWebIdentity().then(setMe, () => setMe(null));
    setPerm(typeof Notification === "undefined" ? "unsupported" : Notification.permission);
  }, []);

  async function enableNotifications() {
    if (typeof Notification === "undefined") return;
    const p = await Notification.requestPermission();
    setPerm(p);
    toast(p === "granted" ? "Notifications enabled" : "Notifications were not allowed", p !== "granted");
  }

  async function resetKey() {
    if (!confirm("Create a new key for this browser?\n\nDevices that trust the old key will need to pair with this browser again.")) return;
    await resetWebIdentity();
    setMe(await getWebIdentity());
    toast("New browser key created");
  }

  return (
    <>
      <PageHeader title="Settings" />
      <div className="stack" style={{ maxWidth: 760 }}>
        <section className="card">
          <div className="card-head"><h2>Appearance</h2></div>
          <div className="tabs">
            {(["system", "dark", "light"] as Theme[]).map((t) => (
              <button key={t} className={theme === t ? "on" : ""} onClick={() => actions.setTheme(t)}>
                <Icon name={t === "light" ? "sun" : t === "dark" ? "moon" : "settings"} size={14} />
                {t[0].toUpperCase() + t.slice(1)}
              </button>
            ))}
          </div>
        </section>

        <section className="card">
          <div className="card-head"><h2>Notifications</h2></div>
          <div className="row wrap">
            <div className="grow">
              <div style={{ fontWeight: 600 }}>Browser notifications</div>
              <div className="small faint">Alerts for pairing requests, sync conflicts and devices going offline while this tab is in the background.</div>
            </div>
            {perm === "granted" ? (
              <span className="badge ok"><Icon name="check" size={12} /> Enabled</span>
            ) : perm === "unsupported" ? (
              <span className="badge">Not supported</span>
            ) : (
              <button className="btn" onClick={enableNotifications} disabled={perm === "denied"}>
                {perm === "denied" ? "Blocked in browser settings" : "Enable"}
              </button>
            )}
          </div>
        </section>

        <section className="card">
          <div className="card-head"><h2>Security</h2></div>
          <dl className="kv left" style={{ margin: 0 }}>
            <dt>Signed in as</dt><dd>{session?.user.name} · {session?.user.email}</dd>
            <dt>Session expires</dt><dd>{session ? new Date(session.expiresAt).toLocaleString() : "—"}</dd>
            <dt>Browser key</dt><dd className="mono">{me ? `${me.algorithm} · ${me.fingerprint}` : "—"}</dd>
          </dl>
          <div className="row wrap" style={{ marginTop: 14 }}>
            <button className="btn" onClick={resetKey}><Icon name="key" size={15} /> Rotate browser key</button>
            <button className="btn" onClick={() => { actions.logout(); router.replace("/login"); }}><Icon name="logout" size={15} /> Sign out</button>
          </div>
        </section>

        <section className="card">
          <div className="card-head"><h2>Demo data</h2></div>
          <div className="row wrap">
            <div className="grow small faint">Restore the sample devices, folders and sync jobs. Your session and browser key are kept.</div>
            <button className="btn danger" onClick={() => { if (confirm("Reset all demo data?")) { actions.resetDemo(); toast("Demo data reset"); } }}>
              <Icon name="refresh" size={15} /> Reset demo
            </button>
          </div>
        </section>

        <p className="small faint">CloudAx web 0.1.0 · protocol v1 · by Axaption</p>
      </div>
    </>
  );
}
