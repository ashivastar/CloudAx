"use client";

import { useCallback, useEffect, useRef, useState } from "react";
import { actions, useStore, type Link } from "@/lib/store";
import { defaultAgentUrl, normalizeAgentUrl, type AgentInfo, type PairingInfo } from "@/lib/agent";
import { getWebIdentity, type WebIdentity } from "@/lib/identity";
import { pairingAction, usePairingState } from "@/lib/pairing";
import { agent, type PairNear } from "@/lib/agent";
import { saveLauncher } from "@/lib/launcher";
import { Icon } from "@/components/Icon";
import { Callout, PageHeader, useAction, useToast } from "@/components/ui";

type Tab = "receive" | "send";

function formatCode(v: string) {
  const c = v.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 8);
  return c.length > 4 ? `${c.slice(0, 4)}-${c.slice(4)}` : c;
}

async function copyText(text: string) {
  try {
    await navigator.clipboard.writeText(text);
  } catch {
    const t = document.createElement("textarea");
    t.value = text;
    document.body.appendChild(t);
    t.select();
    document.execCommand("copy");
    t.remove();
  }
}

function CopyRow({ k, v, copy = true, mono }: { k: string; v: string; copy?: boolean; mono?: boolean }) {
  const toast = useToast();
  return (
    <div className="copy-row">
      <div className="grow">
        <div className="k">{k}</div>
        <div className={`v ${mono ? "mono" : ""}`}>{v}</div>
      </div>
      {copy && (
        <button className="btn tonal sm" onClick={() => copyText(v).then(() => toast(`${k} copied`))}>
          <Icon name="copy" size={16} /> Copy
        </button>
      )}
    </div>
  );
}

export default function PairPage() {
  const [tab, setTabState] = useState<Tab>("receive");
  const pairing = usePairingState();
  const now = useNow();
  const pending = Object.values(pairing.info).reduce((n, i) => n + i.requests.filter((r) => r.expiresAt > now).length, 0);

  useEffect(() => {
    const read = () => setTabState(window.location.hash === "#send" ? "send" : "receive");
    let wanted: string | null = null;
    try {
      wanted = sessionStorage.getItem("cloudax.pairTab");
      sessionStorage.removeItem("cloudax.pairTab");
    } catch {
      /* ignore */
    }
    if (wanted === "send" || wanted === "receive") {
      setTabState(wanted);
      history.replaceState(null, "", `#${wanted}`);
    } else read();
    window.addEventListener("hashchange", read);
    return () => window.removeEventListener("hashchange", read);
  }, []);
  const setTab = (t: Tab) => {
    setTabState(t);
    history.replaceState(null, "", `#${t}`);
  };

  return (
    <>
      <PageHeader title="Pair a device" sub="Link your PC, phone and this Chromebox. Pairing is done once and can be removed any time." />
      <div className={`seg ${tab === "send" ? "right" : ""}`} role="tablist">
        <span className="thumb" />
        <button role="tab" aria-selected={tab === "receive"} className={tab === "receive" ? "on" : ""} onClick={() => setTab("receive")}>
          <Icon name="download" size={19} /> Receive pairing request{pending > 0 ? ` (${pending})` : ""}
        </button>
        <button role="tab" aria-selected={tab === "send"} className={tab === "send" ? "on" : ""} onClick={() => setTab("send")}>
          <Icon name="upload" size={19} /> Send pairing request
        </button>
      </div>
      <div key={tab} className="tab-pane">
        {tab === "receive" ? <Receive pairing={pairing} now={now} onSend={() => setTab("send")} /> : <Send pairing={pairing} />}
      </div>
    </>
  );
}

function useNow() {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const t = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(t);
  }, []);
  return now;
}

function usePcLinks() {
  const links = useStore((s) => s.links);
  const devices = useStore((s) => s.devices);
  return links
    .map((l) => ({ link: l, device: devices.find((d) => d.id === l.deviceId) }))
    .filter((x) => x.device?.platform === "windows");
}

// ---------------------------------------------------------------- Receive

function Receive({ pairing, now, onSend }: { pairing: ReturnType<typeof usePairingState>; now: number; onSend: () => void }) {
  const pcs = usePcLinks();
  const [me, setMe] = useState<WebIdentity | null>(null);
  useEffect(() => {
    getWebIdentity().then(setMe, () => setMe(null));
  }, []);

  if (pcs.length === 0) {
    return (
      <div className="stack">
        <div className="card stack">
          <div className="row" style={{ alignItems: "flex-start" }}>
            <div className="device-icon"><Icon name="web" size={22} /></div>
            <div className="grow">
              <h2 style={{ fontSize: 19 }}>Pair this browser with your PC first</h2>
              <p className="muted" style={{ margin: "6px 0 0" }}>
                A browser can&apos;t accept connections by itself, so this Chromebox receives pairing requests <b>through your PC</b>. Once it&apos;s
                paired, this page shows the PC&apos;s IP address, Wi-Fi and pairing code, and you can accept or reject requests here.
              </p>
            </div>
          </div>
          <button className="btn primary lg" onClick={onSend} style={{ alignSelf: "flex-start" }}>
            <Icon name="upload" size={18} /> Send a pairing request to the PC
          </button>
        </div>
        {me && (
          <div className="card">
            <CopyRow k="This browser's key" v={me.fingerprint} mono />
          </div>
        )}
      </div>
    );
  }

  return (
    <div className="stack">
      {pcs.map(({ link, device }) => (
        <PcReceive key={link.deviceId} link={link} pcName={device?.name ?? "PC"} info={pairing.info[link.deviceId]}
          error={device?.permissions.includes("pairing") ? pairing.error[link.deviceId] : "Manage pairing"} now={now} />
      ))}
      <LauncherCard />
      <Callout tone="warn">
        New devices start read-only. Uploads and deletes are allowed on the device that shares the folder. Codes expire after 5 minutes, requests after 2.
      </Callout>
    </div>
  );
}

function PcReceive({ link, pcName, info, error, now }: { link: Link; pcName: string; info?: PairingInfo; error?: string; now: number }) {
  const run = useAction();
  if (!info) {
    return (
      <div className="card stack">
        <h2 style={{ fontSize: 19 }}>Receive through {pcName}</h2>
        <CopyRow k={`${pcName} — address this browser uses`} v={link.agentUrl.replace(/^https?:\/\//, "")} mono />
        {error ? (
          <Callout tone="warn">
            {error.includes("Manage pairing") || error.includes("may not") ? (
              <>To receive requests and create codes from this Chromebox, allow it once on the PC: <b>CloudAx → Connected apps → this browser → Manage pairing</b>.</>
            ) : (
              error
            )}
          </Callout>
        ) : (
          <div className="muted"><Icon name="loader" size={16} className="spin" /> Loading…</div>
        )}
      </div>
    );
  }
  const reqs = info.requests.filter((r) => r.expiresAt > now);
  const codeLeft = info.code ? Math.max(0, Math.round((info.codeExpiresAt - now) / 1000)) : 0;
  const code = info.code ? `${info.code.slice(0, 4)}-${info.code.slice(4)}` : "";
  return (
    <>
      {reqs.length > 0 && (
        <section className="stack" style={{ gap: 12 }}>
          <h2 style={{ fontSize: 19 }}>Waiting for your answer</h2>
          {reqs.map((r) => (
            <div key={r.id} className="card req stack" style={{ gap: 12 }}>
              <div className="row">
                <div className="device-icon"><Icon name={r.platform === "android" ? "android" : r.platform === "windows" ? "windows" : "web"} size={22} /></div>
                <div className="grow">
                  <div style={{ fontWeight: 700, fontSize: 17 }}>{r.name} wants to pair with {info.name}</div>
                  <div className="small faint">{r.platform} · from {r.ip} · {Math.max(0, Math.round((r.expiresAt - now) / 1000))} s left</div>
                </div>
              </div>
              <div className="fingerprint">{r.fingerprint}</div>
              <div className="row">
                <button className="btn lg grow" onClick={() => run(() => pairingAction(link, "answer", { id: r.id, accept: false }), "Request rejected")}>
                  <Icon name="x" size={18} /> Reject
                </button>
                <button className="btn primary lg grow" onClick={() => run(() => pairingAction(link, "answer", { id: r.id, accept: true }), `Paired ${r.name} with ${info.name}`)}>
                  <Icon name="check" size={18} /> Accept
                </button>
              </div>
            </div>
          ))}
        </section>
      )}

      <div className="card">
        <div className="card-head" style={{ marginBottom: 4 }}>
          <h2>Receiving through {info.name}</h2>
          <span className={`badge ${info.lan ? "ok" : "warn"}`}>{info.lan ? "On this network" : "Network access off"}</span>
        </div>
        {info.addresses.length === 0 && <CopyRow k="IP address" v="Not connected to a network" copy={false} />}
        {info.addresses.map((a) => <CopyRow key={a} k="IP address" v={`${a}:${info.port}`} mono />)}
        <CopyRow k="Wi-Fi / network" v={info.network || "Unknown"} copy={false} />
        <CopyRow k={`${info.name}'s key`} v={info.fingerprint} mono />
        {!info.lan && (
          <div style={{ marginTop: 12 }}>
            <Callout tone="warn">Phones can&apos;t reach {info.name} yet. On the PC: CloudAx → Pair a device → <b>Allow on this network</b>.</Callout>
          </div>
        )}
      </div>

      <div className="card stack" style={{ alignItems: "center", textAlign: "center" }}>
        <h2 style={{ fontSize: 18, alignSelf: "flex-start" }}>Pairing code</h2>
        {info.code ? (
          <>
            <div className="code-big">{code}</div>
            <div className={`small ${codeLeft < 60 ? "" : "faint"}`} style={codeLeft < 60 ? { color: "var(--warn)" } : undefined}>
              Expires in {Math.floor(codeLeft / 60)}:{String(codeLeft % 60).padStart(2, "0")} · single use
            </div>
            <div className="row wrap" style={{ justifyContent: "center" }}>
              <button className="btn tonal" onClick={() => run(() => copyText(code), "Code copied")}><Icon name="copy" size={16} /> Copy code</button>
              <button className="btn" onClick={() => run(() => pairingAction(link, "code", {}))}><Icon name="refresh" size={16} /> New code</button>
              <button className="btn ghost" onClick={() => run(() => pairingAction(link, "code", { cancel: true }))}>Cancel</button>
            </div>
          </>
        ) : (
          <>
            <p className="muted" style={{ margin: 0 }}>Or create a one-time code and type it on the other device, together with the IP address above.</p>
            <button className="btn primary lg" onClick={() => run(() => pairingAction(link, "code", {}))}><Icon name="plus" size={18} /> Create pairing code</button>
          </>
        )}
      </div>
      {reqs.length === 0 && (
        <Callout>
          Waiting for requests. On the phone open CloudAx → <b>+</b> → <b>Send pairing request</b> and pick {info.name}. It shows up here to accept or reject.
          Once paired, the phone&apos;s shared folders appear in Files on this Chromebox too.
        </Callout>
      )}
    </>
  );
}

// ---------------------------------------------------------------- Send

function Send({ pairing }: { pairing: ReturnType<typeof usePairingState> }) {
  const pcs = usePcLinks();
  return (
    <div className="stack">
      <ConnectBrowser paired={pcs.map((p) => p.link.agentUrl)} />
      <NearbyForBrowser />
      <LauncherCard />
      {pcs.map(({ link, device }) => (
        <PcSend key={link.deviceId} link={link} pcName={device?.name ?? "PC"} info={pairing.info[link.deviceId]}
          error={device?.permissions.includes("pairing") ? pairing.error[link.deviceId] : "Manage pairing"} />
      ))}
    </div>
  );
}

function ConnectBrowser({ paired }: { paired: string[] }) {
  const run = useAction();
  const [address, setAddress] = useState("");
  const agentUrl = normalizeAgentUrl(address);
  const [found, setFound] = useState<AgentInfo | null>(null);
  const [probeError, setProbeError] = useState<string | null>(null);
  const [checking, setChecking] = useState(false);
  const [code, setCode] = useState("");
  const [waiting, setWaiting] = useState<"" | "sending" | "waiting">("");
  const cancel = useRef(false);
  const already = paired.includes(agentUrl);
  const [open, setOpen] = useState(paired.length === 0);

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
    const d = defaultAgentUrl();
    setAddress(d.replace(/^https?:\/\//, ""));
    void probe(d);
  }, [probe]);

  useEffect(() => () => void (cancel.current = true), []);

  if (!open) {
    return (
      <button className="card press row" style={{ cursor: "pointer", textAlign: "left", width: "100%", font: "inherit", color: "inherit" }} onClick={() => setOpen(true)}>
        <div className="device-icon"><Icon name="web" size={22} /></div>
        <div className="grow">
          <div style={{ fontWeight: 700 }}>This browser is paired</div>
          <div className="small faint">Pair it with another PC or phone by address</div>
        </div>
        <Icon name="chevron" />
      </button>
    );
  }

  return (
    <div className="card stack">
      <h2 style={{ fontSize: 19 }}>Connect this browser to a PC or phone</h2>
      <div className="row" style={{ alignItems: "flex-start" }}>
        <div className={`device-icon ${found ? "" : "off"}`}><Icon name={found ? "windows" : "devices"} size={22} /></div>
        <div className="grow">
          {checking ? (
            <div className="muted"><Icon name="loader" size={16} className="spin" /> Looking for CloudAx…</div>
          ) : found ? (
            <>
              <div style={{ fontWeight: 700, fontSize: 17 }}>Found: {found.name}{already ? " · already paired" : ""}</div>
              <div className="small faint mono">key {found.fingerprint}</div>
            </>
          ) : (
            <>
              <div style={{ fontWeight: 700 }}>CloudAx not found at {agentUrl}</div>
              <div className="small faint">{probeError}</div>
            </>
          )}
        </div>
        <button type="button" className="btn sm" onClick={() => probe(agentUrl)} disabled={checking}><Icon name="refresh" size={15} /> Check</button>
      </div>
      <div className="field">
        <label htmlFor="addr">Device address</label>
        <input id="addr" className="input mono" value={address} onChange={(e) => setAddress(e.target.value)} onBlur={() => probe(agentUrl)}
          placeholder="192.168.1.15:47102" autoComplete="off" spellCheck={false} />
        <span className="small faint">Shown on the PC or phone under Pair a device → Receive pairing request.</span>
      </div>
      {!found && !checking && agentUrl.startsWith("https://") && agentUrl !== (typeof window !== "undefined" ? window.location.origin : "") && (
        <Callout tone="warn">
          First time on this browser? <a href={agentUrl} target="_blank" rel="noopener noreferrer" style={{ textDecoration: "underline" }}>Open {agentUrl}</a>,
          choose <b>Advanced → Proceed</b>, then press <b>Check</b>.
        </Callout>
      )}

      {waiting ? (
        <div className="callout" style={{ alignItems: "center" }}>
          <Icon name="loader" size={18} className="spin" />
          <div className="grow">{waiting === "sending" ? "Sending the request…" : <>Request sent. <b>Accept it on {found?.name ?? "the device"}</b> (CloudAx → Pair a device). Waiting up to 2 minutes…</>}</div>
          <button className="btn sm" onClick={() => { cancel.current = true; setWaiting(""); }}>Cancel</button>
        </div>
      ) : (
        <div className="grid grid-2" style={{ alignItems: "end" }}>
          <button className="btn primary lg" disabled={!found} onClick={async () => {
            cancel.current = false;
            setWaiting("sending");
            await run(() => actions.requestPair(agentUrl, () => setWaiting("waiting"), () => cancel.current), "Paired! This browser can now open its folders.");
            setWaiting("");
            setOpen(false);
          }}>
            <Icon name="upload" size={18} /> Send pairing request
          </button>
          <div className="row">
            <input className="input mono" style={{ height: 54, fontSize: 18, letterSpacing: ".08em", textAlign: "center" }} value={code} onChange={(e) => setCode(formatCode(e.target.value))} placeholder="Code (optional)"
              autoComplete="off" spellCheck={false} aria-label="Pairing code" />
            <button className="btn lg" disabled={!found || code.replace("-", "").length !== 8} onClick={async () => {
              if (await run(() => actions.pair(agentUrl, code), "Paired!")) { setCode(""); setOpen(false); }
            }}>Pair</button>
          </div>
        </div>
      )}
    </div>
  );
}

function PcSend({ link, pcName, info, error }: { link: Link; pcName: string; info?: PairingInfo; error?: string }) {
  const run = useAction();
  const toast = useToast();
  const [codeFor, setCodeFor] = useState<string | null>(null);
  const [code, setCode] = useState("");
  const [address, setAddress] = useState("");
  const [manualCode, setManualCode] = useState("");

  if (!info) {
    return (
      <div className="card stack">
        <h2 style={{ fontSize: 19 }}>Pair other devices with {pcName}</h2>
        {error ? (
          <Callout tone="warn">
            To find and pair phones from this Chromebox, allow it once on the PC: <b>CloudAx → Connected apps → this browser → Manage pairing</b>.
            Or pair on the phone: CloudAx → <b>+</b> → Send pairing request.
          </Callout>
        ) : (
          <div className="muted"><Icon name="loader" size={16} className="spin" /> Loading…</div>
        )}
      </div>
    );
  }

  const send = (host: string, port: number, fingerprint?: string, c?: string) =>
    run(async () => {
      const r = await pairingAction(link, "send", { host, port, fingerprint, code: c?.replace("-", "") || undefined });
      if (!c) toast(`Request sent from ${info.name}. Accept it on the other device.`);
      else toast(`${info.name} paired with ${r.name ?? host}`);
    });

  const states = ["Connecting…", "Waiting — accept it on the other device", "Paired", "Rejected", "Failed"];
  return (
    <>
      <div className="card">
        <div className="card-head">
          <div>
            <h2>Devices on {info.name}&apos;s network</h2>
            <div className="small faint">{info.network ? `Wi-Fi: ${info.network}` : "Found by the PC"} · pairing adds them to {info.name}, and their folders show up here too</div>
          </div>
          <button className="btn tonal" disabled={info.scanning} onClick={() => run(() => pairingAction(link, "scan", {}))}>
            <Icon name={info.scanning ? "loader" : "search"} size={17} className={info.scanning ? "spin" : ""} /> {info.scanning ? "Scanning…" : "Scan"}
          </button>
        </div>
        {info.nearby.length === 0 && (
          <div className="empty">
            <div className="ico"><Icon name="wifi" size={22} /></div>
            <h3>{info.scanning ? "Scanning this network…" : "No new devices found"}</h3>
            <div className="small">Open CloudAx on the phone and turn on Share (it then accepts connections), or press Scan.</div>
          </div>
        )}
        {info.nearby.map((n) => (
          <div key={n.id} className="list-row" style={{ flexWrap: "wrap" }}>
            <div className="device-icon"><Icon name={n.platform === "android" ? "android" : n.platform === "windows" ? "windows" : "web"} size={22} /></div>
            <div className="grow">
              <div style={{ fontWeight: 700 }}>{n.name}</div>
              <div className="small faint">{n.platform} · {n.ip}</div>
            </div>
            {codeFor === n.id ? (
              <div className="row">
                <input className="input mono" style={{ width: 150, height: 44 }} value={code} onChange={(e) => setCode(formatCode(e.target.value))} placeholder="XXXX-XXXX" autoFocus />
                <button className="btn primary" disabled={code.replace("-", "").length !== 8} onClick={() => { void send(n.ip, n.tlsPort, n.fingerprint, code); setCodeFor(null); setCode(""); }}>Pair</button>
                <button className="btn ghost" onClick={() => setCodeFor(null)}>Cancel</button>
              </div>
            ) : (
              <div className="row">
                <button className="btn" onClick={() => setCodeFor(n.id)}>Use code</button>
                <button className="btn primary" onClick={() => send(n.ip, n.tlsPort, n.fingerprint)}><Icon name="upload" size={16} /> Send request</button>
              </div>
            )}
          </div>
        ))}
      </div>

      <div className="card stack">
        <h2 style={{ fontSize: 18 }}>Pair by IP address</h2>
        <p className="muted" style={{ margin: 0 }}>Type the address the phone shows under Receive pairing request. Leave the code empty to send a request instead.</p>
        <div className="grid grid-2">
          <input className="input mono" value={address} onChange={(e) => setAddress(e.target.value)} placeholder="192.168.1.23:47102" aria-label="IP address" />
          <input className="input mono" value={manualCode} onChange={(e) => setManualCode(formatCode(e.target.value))} placeholder="Code (optional)" aria-label="Pairing code" />
        </div>
        <button className="btn primary lg" style={{ alignSelf: "flex-start" }} disabled={!address.trim()} onClick={() => {
          const m = address.trim().replace(/^https?:\/\//, "").replace(/\/+$/, "").match(/^([0-9a-fA-F.:]+?)(?::(\d+))?$/);
          if (!m) return toast("That doesn't look like an IP address", true);
          void send(m[1], m[2] ? Number(m[2]) : 47102, undefined, manualCode.replace("-", "").length === 8 ? manualCode : undefined);
        }}>
          <Icon name={manualCode.replace("-", "").length === 8 ? "pair" : "upload"} size={18} /> {manualCode.replace("-", "").length === 8 ? "Pair with code" : "Send request"}
        </button>
      </div>

      {info.outgoing.length > 0 && (
        <div className="card">
          <div className="card-head"><h2>Sent requests</h2></div>
          {info.outgoing.map((o) => (
            <div key={o.id} className="list-row">
              <span className={`dot ${o.state === 2 ? "online" : o.state >= 3 ? "" : "idle"}`} style={o.state >= 3 ? { background: "var(--bad)" } : undefined} />
              <div className="grow">
                <div style={{ fontWeight: 650 }}>{o.name} · {o.host}</div>
                <div className="small" style={{ color: o.state >= 3 ? "var(--bad)" : "var(--text-3)" }}>{o.error || states[Math.min(4, Math.max(0, o.state))]}</div>
              </div>
            </div>
          ))}
        </div>
      )}
    </>
  );
}

// ---------------------------------------------------------------- devices the paired PCs/phones see, for this browser

function NearbyForBrowser() {
  const links = useStore((s) => s.links);
  const run = useAction();
  const [peers, setPeers] = useState<PairNear[]>([]);
  const [busy, setBusy] = useState<string | null>(null);
  const [needsTrust, setNeedsTrust] = useState<string | null>(null);
  const cancel = useRef(false);

  useEffect(() => {
    let stop = false;
    const load = async () => {
      const all: PairNear[] = [];
      await Promise.all(
        links.map(async (l) => {
          try {
            for (const p of await agent.peers(l.agentUrl, l.token)) all.push(p);
          } catch {
            /* offline */
          }
        }),
      );
      const known = new Set(links.map((l) => l.deviceId));
      const seen = new Set<string>();
      const list = all.filter((p) => {
        if (known.has(p.id) || seen.has(p.id) || !p.tlsPort || (p.platform !== "android" && p.platform !== "windows")) return false;
        seen.add(p.id);
        return true;
      });
      if (!stop) setPeers(list);
    };
    void load();
    const t = setInterval(load, 5000);
    return () => {
      stop = true;
      clearInterval(t);
    };
  }, [links]);

  useEffect(() => () => void (cancel.current = true), []);
  if (!links.length) return null;

  const connect = async (p: PairNear) => {
    const url = `https://${p.ip.includes(":") ? `[${p.ip}]` : p.ip}:${p.tlsPort}`;
    cancel.current = false;
    setBusy(p.id);
    setNeedsTrust(null);
    try {
      await actions.probe(url);
    } catch {
      setNeedsTrust(url);
      setBusy(null);
      return;
    }
    await run(() => actions.requestPair(url, undefined, () => cancel.current), `Paired with ${p.name}`);
    setBusy(null);
  };

  return (
    <div className="card">
      <div className="card-head">
        <div>
          <h2>Phones and PCs nearby</h2>
          <div className="small faint">Found by your paired devices on this Wi-Fi. Pair this browser straight with one — e.g. your phone.</div>
        </div>
      </div>
      {peers.length === 0 && (
        <div className="small faint">None right now. On the phone open CloudAx with Share on (Pair a device → Receive pairing request).</div>
      )}
      {peers.map((p) => (
        <div key={p.id} className="list-row">
          <div className="device-icon"><Icon name={p.platform === "android" ? "android" : "windows"} size={22} /></div>
          <div className="grow">
            <div style={{ fontWeight: 700 }}>{p.name}</div>
            <div className="small faint">{p.platform} · {p.ip}</div>
          </div>
          {busy === p.id ? (
            <div className="row">
              <span className="small"><Icon name="loader" size={15} className="spin" /> Accept it on {p.name}…</span>
              <button className="btn sm" onClick={() => { cancel.current = true; setBusy(null); }}>Cancel</button>
            </div>
          ) : (
            <button className="btn primary" onClick={() => connect(p)}><Icon name="upload" size={16} /> Pair this browser</button>
          )}
        </div>
      ))}
      {needsTrust && (
        <div style={{ marginTop: 12 }}>
          <Callout tone="warn">
            Chrome doesn&apos;t trust that device&apos;s own certificate yet. <a href={needsTrust} target="_blank" rel="noopener noreferrer" style={{ textDecoration: "underline" }}>Open {needsTrust}</a>,
            choose <b>Advanced → Proceed</b>, close that tab, then press <b>Pair this browser</b> again.
          </Callout>
        </div>
      )}
    </div>
  );
}

function LauncherCard() {
  const run = useAction();
  return (
    <div className="card row" style={{ alignItems: "center", flexWrap: "wrap" }}>
      <div className="device-icon"><Icon name="download" size={22} /></div>
      <div className="grow" style={{ minWidth: 220 }}>
        <div style={{ fontWeight: 700 }}>CloudAx launcher for this Chromebox</div>
        <div className="small faint">Saves CloudAx.html. Keep it in My files and open it any time: Chrome opens CloudAx on your PC or phone, no address to type.</div>
      </div>
      <button className="btn tonal" onClick={() => run(async () => { await saveLauncher(); }, "CloudAx.html saved to Downloads")}>
        <Icon name="download" size={16} /> Save launcher
      </button>
    </div>
  );
}
