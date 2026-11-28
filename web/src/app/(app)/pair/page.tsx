"use client";

import { useCallback, useEffect, useState } from "react";
import { useRouter } from "next/navigation";
import { actions, DEFAULT_AGENT_URL } from "@/lib/store";
import type { AgentInfo } from "@/lib/agent";
import { getWebIdentity, type WebIdentity } from "@/lib/identity";
import { Icon } from "@/components/Icon";
import { Callout, PageHeader, useAction } from "@/components/ui";

export default function PairPage() {
  const router = useRouter();
  const run = useAction();
  const [code, setCode] = useState("");
  const [agentUrl, setAgentUrl] = useState(DEFAULT_AGENT_URL);
  const [found, setFound] = useState<AgentInfo | null>(null);
  const [probeError, setProbeError] = useState<string | null>(null);
  const [checking, setChecking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [me, setMe] = useState<WebIdentity | null>(null);
  const [idError, setIdError] = useState<string | null>(null);

  const probe = useCallback(async (url: string) => {
    setChecking(true);
    try {
      setFound(await actions.probe(url));
      setProbeError(null);
    } catch (e) {
      setFound(null);
      setProbeError((e as Error).message);
    } finally {
      setChecking(false);
    }
  }, []);

  useEffect(() => {
    getWebIdentity().then(setMe, (e) => setIdError((e as Error).message));
    void probe(DEFAULT_AGENT_URL);
  }, [probe]);

  function format(v: string) {
    const c = v.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 8);
    return c.length > 4 ? `${c.slice(0, 4)}-${c.slice(4)}` : c;
  }

  async function submit(e: React.FormEvent) {
    e.preventDefault();
    setBusy(true);
    let id = "";
    const ok = await run(async () => {
      id = (await actions.pair(agentUrl, code)).id;
    });
    setBusy(false);
    if (ok) router.push(`/devices/${id}`);
  }

  return (
    <>
      <PageHeader title="Pair a device" sub="Connect this browser to the CloudAx app on your PC." />
      <div className="grid grid-2" style={{ alignItems: "start" }}>
        <form className="card stack" onSubmit={submit}>
          <div className="row" style={{ alignItems: "flex-start" }}>
            <div className={`device-icon ${found ? "" : "off"}`}><Icon name={found ? "windows" : "devices"} size={20} /></div>
            <div className="grow">
              {checking ? (
                <div className="muted"><Icon name="loader" size={14} className="spin" /> Looking for CloudAx on this PC…</div>
              ) : found ? (
                <>
                  <div style={{ fontWeight: 650 }}>Found: {found.name}</div>
                  <div className="small faint">CloudAx {found.appVersion} · key {found.fingerprint}</div>
                </>
              ) : (
                <>
                  <div style={{ fontWeight: 650 }}>CloudAx app not found</div>
                  <div className="small faint">{probeError}</div>
                </>
              )}
            </div>
            <button type="button" className="btn sm" onClick={() => probe(agentUrl)} disabled={checking}>
              <Icon name="refresh" size={14} /> Check
            </button>
          </div>

          <ol className="muted" style={{ paddingLeft: 18, margin: 0 }}>
            <li>Open <b>CloudAx</b> on the PC → <b>Pairing</b> → <b>Create pairing code</b>.</li>
            <li>Compare the key above with the fingerprint on the app&apos;s Overview page.</li>
            <li>Type the 8-character code below (valid 5 minutes, single use).</li>
          </ol>

          <div className="field">
            <label htmlFor="code">Pairing code</label>
            <input id="code" className="input code-input" value={code} onChange={(e) => setCode(format(e.target.value))} placeholder="XXXX-XXXX" autoComplete="off" spellCheck={false} />
          </div>

          <details>
            <summary className="small muted" style={{ cursor: "pointer" }}>Advanced: agent address</summary>
            <div className="field" style={{ marginTop: 8 }}>
              <input className="input mono" value={agentUrl} onChange={(e) => setAgentUrl(e.target.value.trim())} onBlur={() => probe(agentUrl)} />
              <span className="small faint">Default {DEFAULT_AGENT_URL}. The agent only listens on this PC (loopback).</span>
            </div>
          </details>

          <button className="btn primary" type="submit" disabled={busy || !found || code.replace("-", "").length !== 8} style={{ height: 40 }}>
            <Icon name={busy ? "loader" : "pair"} size={16} className={busy ? "spin" : ""} /> {busy ? "Pairing…" : "Pair device"}
          </button>
          <Callout>
            A newly paired browser gets <b>read-only</b> access. Upload and delete rights are granted on the device itself, under Connected apps.
          </Callout>
        </form>

        <section className="card stack">
          <div>
            <h2 style={{ fontSize: 15 }}>This browser&apos;s identity</h2>
            <p className="muted small" style={{ margin: "4px 0 0" }}>
              Generated here with WebCrypto; the private key can&apos;t be exported. The device stores this fingerprint, so you can tell
              your paired browsers apart under Connected apps.
            </p>
          </div>
          {idError ? (
            <Callout tone="bad">Couldn&apos;t create a device key in this browser: {idError}</Callout>
          ) : me ? (
            <>
              <div className="fingerprint">{me.fingerprint}</div>
              <dl className="kv left" style={{ margin: 0 }}>
                <dt>Algorithm</dt><dd>{me.algorithm}</dd>
                <dt>Private key</dt><dd>Non-extractable, stored in IndexedDB</dd>
                <dt>Created</dt><dd>{new Date(me.createdAt).toLocaleString()}</dd>
              </dl>
            </>
          ) : (
            <div className="muted small"><Icon name="loader" size={14} className="spin" /> Generating key…</div>
          )}
        </section>
      </div>
    </>
  );
}
