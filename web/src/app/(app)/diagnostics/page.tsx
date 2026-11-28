"use client";

import { useCallback, useEffect, useState } from "react";
import { useStore } from "@/lib/store";
import { PATH_LABEL } from "@/lib/format";
import { Icon } from "@/components/Icon";
import { Callout, PageHeader, PlatformIcon, Quality } from "@/components/ui";

type Level = "ok" | "warn" | "bad";
interface Check { label: string; level: Level; detail: string }

function browserChecks(): Check[] {
  const nav = navigator as Navigator & { connection?: { effectiveType?: string; downlink?: number; type?: string } };
  const w = window as Window & { showDirectoryPicker?: unknown };
  const c: Check[] = [];
  c.push(window.isSecureContext
    ? { label: "Secure context", level: "ok", detail: "HTTPS (or localhost) — crypto and WebRTC are allowed" }
    : { label: "Secure context", level: "bad", detail: "Page is not served over HTTPS; crypto features are blocked" });
  c.push(navigator.onLine
    ? { label: "Network", level: "ok", detail: nav.connection?.effectiveType ? `Online · ${nav.connection.effectiveType}${nav.connection.downlink ? ` · ~${nav.connection.downlink} Mbps` : ""}` : "Online" }
    : { label: "Network", level: "bad", detail: "Browser reports offline" });
  c.push(typeof RTCPeerConnection !== "undefined"
    ? { label: "WebRTC", level: "ok", detail: "Available — used for direct browser↔device transfers" }
    : { label: "WebRTC", level: "bad", detail: "Not available — browser transfers would need the relay" });
  c.push(crypto?.subtle
    ? { label: "WebCrypto", level: "ok", detail: "Available — device key and file hashing work" }
    : { label: "WebCrypto", level: "bad", detail: "Missing" });
  c.push(typeof w.showDirectoryPicker === "function"
    ? { label: "File System Access API", level: "ok", detail: "Folder picking supported (Chromium)" }
    : { label: "File System Access API", level: "warn", detail: "Not supported — single-file upload/download still works" });
  c.push("serviceWorker" in navigator
    ? { label: "Service workers", level: "ok", detail: "Supported — background notifications possible" }
    : { label: "Service workers", level: "warn", detail: "Not supported" });
  c.push(typeof Notification === "undefined"
    ? { label: "Notifications", level: "warn", detail: "Not supported" }
    : Notification.permission === "granted"
      ? { label: "Notifications", level: "ok", detail: "Allowed" }
      : { label: "Notifications", level: "warn", detail: `Permission: ${Notification.permission} (enable in Settings)` });
  c.push({ label: "Coordination server", level: "warn", detail: "Not deployed yet — internet connections between devices come later" });
  return c;
}

interface IceResult { host4: number; host6: number; mdns: number; srflx: string[]; relay: number; ms: number; error?: string }

async function iceTest(stun: string): Promise<IceResult> {
  const t0 = performance.now();
  const res: IceResult = { host4: 0, host6: 0, mdns: 0, srflx: [], relay: 0, ms: 0 };
  let pc: RTCPeerConnection | null = null;
  try {
    pc = new RTCPeerConnection({ iceServers: stun ? [{ urls: stun }] : [] });
    pc.createDataChannel("probe");
    const done = new Promise<void>((resolve) => {
      const timer = setTimeout(resolve, 5000);
      pc!.onicegatheringstatechange = () => {
        if (pc!.iceGatheringState === "complete") { clearTimeout(timer); resolve(); }
      };
    });
    pc.onicecandidate = (e) => {
      const c = e.candidate;
      if (!c || !c.candidate) return;
      const addr = c.address ?? c.candidate.split(" ")[4] ?? "";
      const type = c.type ?? (c.candidate.match(/ typ (\w+)/)?.[1] as RTCIceCandidateType | undefined);
      if (type === "host") {
        if (addr.endsWith(".local")) res.mdns++;
        else if (addr.includes(":")) res.host6++;
        else res.host4++;
      } else if (type === "srflx") {
        if (!res.srflx.includes(addr)) res.srflx.push(addr);
      } else if (type === "relay") res.relay++;
    };
    await pc.setLocalDescription(await pc.createOffer());
    await done;
  } catch (e) {
    res.error = (e as Error).message;
  } finally {
    pc?.close();
  }
  res.ms = Math.round(performance.now() - t0);
  return res;
}

export default function DiagnosticsPage() {
  const devices = useStore((s) => s.devices);
  const [checks, setChecks] = useState<Check[]>([]);
  const [stun, setStun] = useState("");
  const [ice, setIce] = useState<IceResult | null>(null);
  const [running, setRunning] = useState(false);

  useEffect(() => setChecks(browserChecks()), []);

  const runIce = useCallback(async () => {
    setRunning(true);
    setIce(await iceTest(stun.trim()));
    setRunning(false);
  }, [stun]);

  return (
    <>
      <PageHeader title="Diagnostics" sub="What this browser can do, and how each device is reachable." />
      <div className="stack">
        <div className="grid grid-2" style={{ alignItems: "start" }}>
          <section className="card">
            <div className="card-head">
              <h2>This browser</h2>
              <button className="btn ghost sm" onClick={() => setChecks(browserChecks())}><Icon name="refresh" size={14} /> Re-check</button>
            </div>
            {checks.map((c) => (
              <div key={c.label} className="check">
                <span className={`st ${c.level}`}><Icon name={c.level === "ok" ? "check" : c.level === "warn" ? "alert" : "x"} size={13} /></span>
                <div className="grow">
                  <div style={{ fontWeight: 600 }}>{c.label}</div>
                  <div className="small faint">{c.detail}</div>
                </div>
              </div>
            ))}
          </section>

          <section className="card stack">
            <div>
              <h2 style={{ fontSize: 15 }}>Peer-to-peer test (real)</h2>
              <p className="small muted" style={{ margin: "4px 0 0" }}>
                Gathers this browser&apos;s WebRTC candidates. Host candidates show local reachability; a STUN server reveals the
                public address and whether direct internet connections are likely.
              </p>
            </div>
            <div className="field">
              <label htmlFor="stun">STUN server (optional, self-hosted)</label>
              <input id="stun" className="input mono" value={stun} onChange={(e) => setStun(e.target.value)} placeholder="stun:stun.axaption.com:3478" />
            </div>
            <button className="btn primary" onClick={runIce} disabled={running}>
              <Icon name={running ? "loader" : "play"} size={15} className={running ? "spin" : ""} /> {running ? "Gathering candidates…" : "Run test"}
            </button>
            {ice && (
              ice.error ? <Callout tone="bad">Test failed: {ice.error}</Callout> : (
                <>
                  <dl className="kv" style={{ margin: 0 }}>
                    <dt>Host IPv4</dt><dd>{ice.host4}</dd>
                    <dt>Host IPv6</dt><dd>{ice.host6}</dd>
                    <dt>mDNS-masked hosts</dt><dd>{ice.mdns}</dd>
                    <dt>Public (srflx)</dt><dd className="mono">{ice.srflx.length ? ice.srflx.join(", ") : "—"}</dd>
                    <dt>Duration</dt><dd>{ice.ms} ms</dd>
                  </dl>
                  <Callout tone={ice.srflx.length || ice.host6 || (!stun.trim() && ice.host4 + ice.mdns > 0) ? undefined : "warn"}>
                    {interpret(ice, !!stun.trim())}
                  </Callout>
                </>
              )
            )}
          </section>
        </div>

        <section className="card">
          <div className="card-head"><h2>Device reachability</h2><span className="small faint">Live · checked every 5 s</span></div>
          {devices.length === 0 && <p className="small faint" style={{ margin: 0 }}>No paired devices yet.</p>}
          {devices.map((d) => (
            <div key={d.id} className="perm-row">
              <PlatformIcon device={d} size={18} />
              <div className="grow">
                <div style={{ fontWeight: 600 }}>{d.name}</div>
                <div className="small faint">
                  {d.presence === "offline" ? "Offline — CloudAx app not reachable" : `${PATH_LABEL[d.path]} · ${d.latencyMs ?? "—"} ms`}
                  {d.publicEndpoint && ` · ${d.publicEndpoint}`}
                </div>
              </div>
              <Quality value={d.quality} presence={d.presence} />
            </div>
          ))}
        </section>
      </div>
    </>
  );
}

function interpret(r: IceResult, usedStun: boolean): string {
  if (!usedStun) {
    return r.host4 + r.host6 + r.mdns > 0
      ? "Local candidates found — direct LAN transfers will work. Add a STUN server to test internet reachability."
      : "No local candidates — the browser may be blocking WebRTC (privacy setting or extension).";
  }
  if (r.srflx.length === 0) return "STUN gave no public address. The server may be unreachable or UDP is blocked — relay fallback would be needed.";
  const cgnat = r.srflx.some((a) => /^100\.(6[4-9]|[7-9]\d|1[01]\d|12[0-7])\./.test(a));
  if (cgnat) return "Public address is in the CGNAT range (100.64.0.0/10). Direct IPv4 from outside is unlikely; prefer IPv6 or relay.";
  if (r.host6 > 0 || r.srflx.some((a) => a.includes(":"))) return "Public address and IPv6 found — direct peer-to-peer connections are very likely.";
  return "Public IPv4 found — UDP hole punching should work for most networks.";
}
