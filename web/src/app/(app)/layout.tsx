"use client";

import { useEffect, useMemo, useRef, useState } from "react";
import Link from "next/link";
import { usePathname, useRouter } from "next/navigation";
import { actions, useStore } from "@/lib/store";
import { useShares } from "@/lib/shares";
import { usePendingRequests } from "@/lib/pairing";
import { Icon, type IconName } from "@/components/Icon";
import { LogoMark } from "@/components/Logo";
import { ago } from "@/lib/format";

const PILL: { href: string; label: string; icon: IconName; match?: string[] }[] = [
  { href: "/dashboard", label: "Home", icon: "dashboard" },
  { href: "/devices", label: "Devices", icon: "devices", match: ["/device"] },
  { href: "/files", label: "Files", icon: "folder" },
  // + sits here
  { href: "/share", label: "Share", icon: "folderPlus" },
  { href: "/transfers", label: "Transfers", icon: "transfer" },
];
const MORE: { href: string; label: string; icon: IconName; sub: string }[] = [
  { href: "/sync", label: "Sync", icon: "sync", sub: "Folder synchronization status" },
  { href: "/diagnostics", label: "Diagnostics", icon: "pulse", sub: "Connection checks and logs" },
  { href: "/settings", label: "Settings", icon: "settings", sub: "Theme, this browser, data" },
];

export default function AppLayout({ children }: { children: React.ReactNode }) {
  const pathname = usePathname();
  const router = useRouter();
  const ready = useStore((s) => s.ready);
  const transfers = useStore((s) => s.transfers);
  const devices = useStore((s) => s.devices);
  const active = useMemo(() => transfers.filter((t) => t.state === "active" || t.state === "hashing").length, [transfers]);
  const online = devices.filter((d) => d.presence !== "offline").length;
  const sharing = useShares((s) => s.shares).filter((x) => x.permission === "granted").length;
  const pending = usePendingRequests();
  const [sheet, setSheet] = useState<"" | "pair" | "more">("");

  // Material ripple on buttons, pill items and sheet options
  useEffect(() => {
    const down = (e: PointerEvent) => {
      const el = (e.target as HTMLElement | null)?.closest<HTMLElement>(".btn, .pill-item, .plus, .sheet-option, .seg button, .tabs button");
      if (!el || (el as HTMLButtonElement).disabled) return;
      const r = el.getBoundingClientRect();
      const d = Math.max(r.width, r.height) * 2.2;
      const ink = document.createElement("span");
      ink.className = "ripple-ink";
      ink.style.width = ink.style.height = `${d}px`;
      ink.style.left = `${e.clientX - r.left - d / 2}px`;
      ink.style.top = `${e.clientY - r.top - d / 2}px`;
      el.appendChild(ink);
      setTimeout(() => ink.remove(), 600);
    };
    document.addEventListener("pointerdown", down);
    return () => document.removeEventListener("pointerdown", down);
  }, []);

  useEffect(() => setSheet(""), [pathname]);

  /** Opens /pair on a tab; works from any page and from /pair itself. */
  const openPair = (tab: "receive" | "send") => {
    setSheet("");
    try {
      sessionStorage.setItem("cloudax.pairTab", tab);
    } catch {
      /* ignore */
    }
    if (pathname.replace(/\/$/, "") === "/pair") window.location.hash = tab;
    else router.push("/pair/");
  };

  if (!ready) return <div className="loader">Loading CloudAx…</div>;

  const isOn = (href: string, match?: string[]) => pathname.startsWith(href) || !!match?.some((m) => pathname === m || pathname.startsWith(m + "/"));
  const item = (n: (typeof PILL)[number]) => (
    <Link key={n.href} href={n.href} className={`pill-item ${isOn(n.href, n.match) ? "active" : ""}`} aria-label={n.label} title={n.label}>
      <Icon name={n.icon} size={22} />
      <span className="lbl">{n.label}</span>
      {n.href === "/transfers" && active > 0 && <span className="count">{active}</span>}
      {n.href === "/share" && sharing > 0 && <span className="count" style={{ background: "var(--accent)" }}>{sharing}</span>}
    </Link>
  );
  const moreOn = MORE.some((m) => pathname.startsWith(m.href));

  return (
    <div className="app">
      <header className="appbar">
        <Link href="/dashboard" className="brand">
          <LogoMark />
          <div>
            <div className="brand-name">CloudAx</div>
            <div className="brand-sub">by Axaption</div>
          </div>
        </Link>
        <div className="grow" />
        <span className="status-chip">
          <span className={`dot ${online ? "online" : "offline"}`} />
          {devices.length === 0 ? "No devices paired" : `${online} of ${devices.length} online`}
        </span>
        <Notifications />
        <ThemeButton />
      </header>
      <main className="content" key={pathname}>{children}</main>

      <nav className="pillbar" aria-label="Main">
        {PILL.slice(0, 3).map(item)}
        <span className="plus-wrap">
          <button className={`plus ${sheet === "pair" ? "open" : ""}`} aria-label="Pair a device" title="Pair a device" onClick={() => setSheet(sheet === "pair" ? "" : "pair")}>
            <Icon name="plus" size={30} strokeWidth={2.4} />
          </button>
          {pending > 0 && <span className="count">{pending}</span>}
        </span>
        {PILL.slice(3).map(item)}
        <button className={`pill-item ${moreOn ? "active" : ""}`} aria-label="More" title="More" onClick={() => setSheet(sheet === "more" ? "" : "more")}>
          <Icon name="more" size={22} strokeWidth={3.2} />
          <span className="lbl">More</span>
        </button>
      </nav>

      {sheet && (
        <>
          <div className="scrim" onClick={() => setSheet("")} />
          <div className="sheet" role="dialog" aria-modal="true" aria-label={sheet === "pair" ? "Pair a device" : "More"}>
            <div className="grab" />
            {sheet === "pair" ? (
              <>
                <h2>Pair a device</h2>
                <p className="muted" style={{ margin: "4px 0 6px" }}>Link your PC, phone and this Chromebox.</p>
                <button className="sheet-option" onClick={() => openPair("receive")}>
                  <span className="ico"><Icon name="download" size={26} />{pending > 0 && <span className="count">{pending}</span>}</span>
                  <span><b>Receive pairing request</b><span className="sub">{pending > 0 ? `${pending} waiting · ` : ""}IP address, pairing code, accept or reject requests</span></span>
                </button>
                <button className="sheet-option" onClick={() => openPair("send")}>
                  <span className="ico"><Icon name="upload" size={26} /></span>
                  <span><b>Send pairing request</b><span className="sub">Scan the Wi-Fi for devices or type an IP address</span></span>
                </button>
              </>
            ) : (
              <>
                <h2>More</h2>
                {MORE.map((m) => (
                  <button key={m.href} className="sheet-option" onClick={() => router.push(m.href)}>
                    <span className="ico"><Icon name={m.icon} size={24} /></span>
                    <span><b>{m.label}</b><span className="sub">{m.sub}</span></span>
                  </button>
                ))}
              </>
            )}
          </div>
        </>
      )}
    </div>
  );
}

function ThemeButton() {
  const theme = useStore((s) => s.theme);
  const isLight =
    theme === "light" || (theme === "system" && typeof window !== "undefined" && matchMedia("(prefers-color-scheme: light)").matches);
  return (
    <button className="btn ghost icon" onClick={() => actions.setTheme(isLight ? "dark" : "light")} aria-label="Toggle theme" title="Toggle theme">
      <Icon name={isLight ? "moon" : "sun"} />
    </button>
  );
}

function Notifications() {
  const notices = useStore((s) => s.notices);
  const [open, setOpen] = useState(false);
  const ref = useRef<HTMLDivElement>(null);
  const unread = notices.filter((n) => !n.read).length;

  useEffect(() => {
    if (!open) return;
    const close = (e: MouseEvent) => {
      if (!ref.current?.contains(e.target as Node)) setOpen(false);
    };
    const esc = (e: KeyboardEvent) => e.key === "Escape" && setOpen(false);
    document.addEventListener("mousedown", close);
    document.addEventListener("keydown", esc);
    return () => {
      document.removeEventListener("mousedown", close);
      document.removeEventListener("keydown", esc);
    };
  }, [open]);

  return (
    <div ref={ref} style={{ position: "relative" }}>
      <button
        className="btn ghost icon"
        aria-label={`Notifications${unread ? `, ${unread} unread` : ""}`}
        aria-expanded={open}
        onClick={() => {
          setOpen((o) => !o);
          if (!open && unread) setTimeout(actions.markNoticesRead, 1500);
        }}
        style={{ position: "relative" }}
      >
        <Icon name="bell" />
        {unread > 0 && (
          <span style={{ position: "absolute", top: 6, right: 7, width: 8, height: 8, borderRadius: 9, background: "var(--bad)" }} />
        )}
      </button>
      {open && (
        <div className="popover">
          <div className="card-head" style={{ padding: "12px 14px", margin: 0, borderBottom: "1px solid var(--line)" }}>
            <h2>Notifications</h2>
            <span className="small faint">{unread} unread</span>
          </div>
          <div style={{ maxHeight: 380, overflowY: "auto" }}>
            {notices.length === 0 && <div className="empty small">You&apos;re all caught up.</div>}
            {notices.map((n) => (
              <div key={n.id} className={`notice ${n.read ? "" : "unread"}`}>
                <Icon
                  name={n.level === "info" ? "info" : "alert"}
                  size={16}
                  style={{ color: n.level === "error" ? "var(--bad)" : n.level === "warn" ? "var(--warn)" : "var(--accent-2)", flex: "none", marginTop: 2 }}
                />
                <div>
                  <div>{n.text}</div>
                  <div className="small faint">{ago(n.time)}</div>
                </div>
              </div>
            ))}
          </div>
        </div>
      )}
    </div>
  );
}
