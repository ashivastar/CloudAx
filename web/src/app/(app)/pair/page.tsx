"use client";

import { useEffect, useState } from "react";
import { useRouter } from "next/navigation";
import { actions } from "@/lib/store";
import { getWebIdentity, type WebIdentity } from "@/lib/identity";
import { Icon } from "@/components/Icon";
import { Callout, PageHeader, useAction } from "@/components/ui";

export default function PairPage() {
  const router = useRouter();
  const run = useAction();
  const [code, setCode] = useState("");
  const [name, setName] = useState("");
  const [me, setMe] = useState<WebIdentity | null>(null);
  const [idError, setIdError] = useState<string | null>(null);

  useEffect(() => {
    getWebIdentity().then(setMe, (e) => setIdError((e as Error).message));
  }, []);

  function format(v: string) {
    const c = v.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 8);
    return c.length > 4 ? `${c.slice(0, 4)}-${c.slice(4)}` : c;
  }

  async function submit(e: React.FormEvent) {
    e.preventDefault();
    let id = "";
    const ok = await run(() => {
      id = actions.pairWithCode(code, name).id;
    });
    if (ok) router.push(`/devices/${id}`);
  }

  return (
    <>
      <PageHeader title="Pair a device" sub="Link a device running CloudAx to your network." />
      <div className="grid grid-2" style={{ alignItems: "start" }}>
        <form className="card stack" onSubmit={submit}>
          <div>
            <h2 style={{ fontSize: 15 }}>Enter the pairing code</h2>
            <ol className="muted" style={{ paddingLeft: 18, margin: "8px 0 0" }}>
              <li>Open CloudAx on the device you want to add.</li>
              <li>Go to <b>Pair → Show code</b>. A code like <span className="mono">K7QD-29XF</span> appears (valid for 5 minutes).</li>
              <li>Type it below. On a phone you can scan the QR code from another CloudAx app instead.</li>
            </ol>
          </div>
          <div className="field">
            <label htmlFor="code">Pairing code</label>
            <input id="code" className="input code-input" value={code} onChange={(e) => setCode(format(e.target.value))} placeholder="XXXX-XXXX" autoComplete="off" spellCheck={false} inputMode="text" />
          </div>
          <div className="field">
            <label htmlFor="dname">Name for this device (optional)</label>
            <input id="dname" className="input" value={name} onChange={(e) => setName(e.target.value)} placeholder="e.g. Living room PC" />
          </div>
          <button className="btn primary" type="submit" disabled={code.replace("-", "").length !== 8} style={{ height: 40 }}>
            <Icon name="pair" size={16} /> Pair device
          </button>
          <Callout>
            Pairing only creates a trusted link. A new device gets <b>no access</b> to anything until you compare fingerprints and
            authorize it.
          </Callout>
        </form>

        <section className="card stack">
          <div>
            <h2 style={{ fontSize: 15 }}>This browser&apos;s identity</h2>
            <p className="muted small" style={{ margin: "4px 0 0" }}>
              Generated on this device with WebCrypto. The private key can&apos;t be exported — not even by CloudAx. Devices you pair
              will show this fingerprint so you can confirm it&apos;s really you.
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
