"use client";

import { useEffect, useMemo, useRef, useState } from "react";
import Link from "next/link";
import { usePathname } from "next/navigation";
import { actions, useStore } from "@/lib/store";
import { useShares } from "@/lib/shares";
import { Icon, type IconName } from "@/components/Icon";
import { LogoMark } from "@/components/Logo";
import { ago } from "@/lib/format";

const NAV: { href: string; label: string; icon: IconName }[] = [
  { href: "/dashboard", label: "Dashboard", icon: "dashboard" },
  { href: "/devices", label: "Devices", icon: "devices" },
  { href: "/files", label: "Files", icon: "folder" },
  { href: "/share", label: "Share folders", icon: "folderPlus" },
  { href: "/transfers", label: "Transfers", icon: "transfer" },
  { href: "/sync", label: "Sync", icon: "sync" },
  { href: "/pair", label: "Pair device", icon: "pair" },
  { href: "/diagnostics", label: "Diagnostics", icon: "pulse" },
  { href: "/settings", label: "Settings", icon: "settings" },
];

export default function AppLayout({ children }: { children: React.ReactNode }) {
  const pathname = usePathname();
  const ready = useStore((s) => s.ready);
  const transfers = useStore((s) => s.transfers);
  const devices = useStore((s) => s.devices);
  const active = useMemo(() => transfers.filter((t) => t.state === "active" || t.state === "hashing").length, [transfers]);
  const online = devices.filter((d) => d.presence !== "offline").length;
  const sharing = useShares((s) => s.shares).filter((x) => x.permission === "granted").length;

  if (!ready) return <div className="loader">Loading CloudAx…</div>;

  return (
    <div className="shell">
      <aside className="sidebar">
        <div className="brand">
          <LogoMark />
          <div>
            <div className="brand-name">CloudAx</div>
            <div className="brand-sub">by Axaption</div>
          </div>
        </div>
        <nav className="nav" aria-label="Main">
          {NAV.map((n) => (
            <Link key={n.href} href={n.href} className={pathname.startsWith(n.href) || (n.href === "/devices" && pathname.startsWith("/device")) ? "active" : ""}>
              <Icon name={n.icon} size={18} />
              <span>{n.label}</span>
              {n.href === "/transfers" && active > 0 && <span className="count">{active}</span>}
              {n.href === "/share" && sharing > 0 && <span className="count">{sharing}</span>}
            </Link>
          ))}
        </nav>
        <div className="sidebar-foot">
          <div className="row" style={{ gap: 8, color: "var(--text-2)", fontWeight: 600 }}>
            <span className={`dot ${online ? "online" : "offline"}`} />
            {devices.length === 0 ? "No devices paired" : `${online} of ${devices.length} online`}
          </div>
          <div className="ellipsis">Local mode · this browser</div>
        </div>
      </aside>
      <div className="main">
        <header className="topbar">
          <span className="small faint">Live data from your paired devices</span>
          <div className="grow" />
          <Notifications />
          <ThemeButton />
        </header>
        <main className="content">{children}</main>
      </div>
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
