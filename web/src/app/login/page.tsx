"use client";

import { useEffect, useState } from "react";
import { useRouter } from "next/navigation";
import { actions, useStore } from "@/lib/store";
import { Icon } from "@/components/Icon";
import { LogoMark } from "@/components/Logo";
import { Callout } from "@/components/ui";

export default function LoginPage() {
  const router = useRouter();
  const ready = useStore((s) => s.ready);
  const session = useStore((s) => s.session);
  const [name, setName] = useState("");
  const [email, setEmail] = useState("");

  useEffect(() => {
    if (ready && session) router.replace("/dashboard");
  }, [ready, session, router]);

  function submit(e: React.FormEvent) {
    e.preventDefault();
    actions.loginDemo(name.trim(), email.trim());
    router.replace("/dashboard");
  }

  return (
    <div className="auth">
      <section className="auth-art">
        <div className="row">
          <LogoMark size={36} />
          <div>
            <div className="brand-name">CloudAx</div>
            <div className="brand-sub" style={{ color: "#8b97ad" }}>by Axaption</div>
          </div>
        </div>
        <div>
          <h1>One private network for all your devices.</h1>
          <p>
            Manage your Windows PC, Android phone and Chromebox from any browser. Files move directly between your devices —
            not through someone else&apos;s cloud.
          </p>
          <div className="auth-points">
            <div><Icon name="shield" size={18} /> End-to-end encrypted, device-key identities</div>
            <div><Icon name="wifi" size={18} /> Direct on LAN, peer-to-peer over the internet</div>
            <div><Icon name="lock" size={18} /> Nothing is shared until you authorize it</div>
          </div>
        </div>
        <div className="small" style={{ color: "#6f7b91" }}>connect.axaption.com · self-hosted</div>
      </section>

      <section className="auth-form">
        <form className="card stack" onSubmit={submit}>
          <div>
            <h2 style={{ fontSize: 20 }}>Sign in to CloudAx</h2>
            <p className="muted" style={{ margin: "4px 0 0" }}>Web control panel</p>
          </div>
          <Callout tone="warn">
            <b>Demo mode.</b> The coordination server isn&apos;t running yet, so sign-in is local to this browser and the
            devices are sample data. No password is needed or stored.
          </Callout>
          <div className="field">
            <label htmlFor="name">Your name</label>
            <input id="name" className="input" value={name} onChange={(e) => setName(e.target.value)} placeholder="Axaption" autoComplete="name" />
          </div>
          <div className="field">
            <label htmlFor="email">Email</label>
            <input id="email" className="input" type="email" value={email} onChange={(e) => setEmail(e.target.value)} placeholder="owner@axaption.com" autoComplete="email" />
          </div>
          <button className="btn primary" type="submit" style={{ height: 40 }}>
            Continue in demo mode <Icon name="chevron" size={16} />
          </button>
          <p className="small faint" style={{ margin: 0 }}>
            When the server is live, sign-in will use your account plus this browser&apos;s own device key, generated on first visit.
          </p>
        </form>
      </section>
    </div>
  );
}
