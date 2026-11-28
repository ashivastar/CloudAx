"use client";

import { createContext, useCallback, useContext, useState, type ReactNode } from "react";
import { Icon, type IconName } from "./Icon";
import type { ConnectionPath, Device, Presence } from "@/lib/protocol";
import { PATH_LABEL, PRESENCE_LABEL } from "@/lib/format";

export function PageHeader({ title, sub, children }: { title: string; sub?: ReactNode; children?: ReactNode }) {
  return (
    <div className="page-head">
      <div>
        <h1>{title}</h1>
        {sub && <p>{sub}</p>}
      </div>
      {children && <div className="row wrap">{children}</div>}
    </div>
  );
}

export function Empty({ icon, title, children }: { icon: IconName; title: string; children?: ReactNode }) {
  return (
    <div className="empty">
      <div className="ico">
        <Icon name={icon} size={22} />
      </div>
      <h3>{title}</h3>
      {children}
    </div>
  );
}

export function Callout({ tone, children }: { tone?: "warn" | "bad"; children: ReactNode }) {
  return (
    <div className={`callout ${tone ?? ""}`}>
      <Icon name={tone ? "alert" : "info"} size={16} />
      <div>{children}</div>
    </div>
  );
}

export function PresenceBadge({ presence }: { presence: Presence }) {
  return (
    <span className="badge">
      <span className={`dot ${presence}`} />
      {PRESENCE_LABEL[presence]}
    </span>
  );
}

export function PathBadge({ path }: { path: ConnectionPath }) {
  const tone = path === "none" ? "" : path === "relay" ? "warn" : "accent";
  const icon: IconName = path === "lan" ? "wifi" : path === "relay" ? "relay" : "globe";
  return (
    <span className={`badge ${tone}`}>
      {path !== "none" && <Icon name={icon} size={12} />}
      {PATH_LABEL[path]}
    </span>
  );
}

export function Quality({ value, presence }: { value: number; presence: Presence }) {
  const bars = presence === "offline" ? 0 : Math.ceil(value / 25);
  const cls = value >= 70 ? "" : value >= 45 ? "mid" : "low";
  return (
    <span className={`quality ${cls}`} title={`Connection quality ${presence === "offline" ? 0 : value}/100`}>
      {[5, 8, 11, 14].map((h, i) => (
        <i key={h} style={{ height: h }} className={i < bars ? "on" : ""} />
      ))}
    </span>
  );
}

export function Progress({ value, tone }: { value: number; tone?: "ok" | "bad" | "paused" }) {
  return (
    <div className={`progress ${tone ?? ""}`} role="progressbar" aria-valuenow={Math.round(value * 100)} aria-valuemin={0} aria-valuemax={100}>
      <span style={{ width: `${Math.max(0, Math.min(1, value)) * 100}%` }} />
    </div>
  );
}

export function Switch({
  checked,
  onChange,
  disabled,
  label,
}: {
  checked: boolean;
  onChange: (v: boolean) => void;
  disabled?: boolean;
  label: string;
}) {
  return (
    <label className="switch">
      <input type="checkbox" checked={checked} disabled={disabled} onChange={(e) => onChange(e.target.checked)} aria-label={label} />
      <span />
    </label>
  );
}

export function PlatformIcon({ device, size = 20 }: { device: Pick<Device, "platform" | "presence">; size?: number }) {
  return (
    <div className={`device-icon ${device.presence === "offline" ? "off" : ""}`}>
      <Icon name={device.platform} size={size} />
    </div>
  );
}

// ---------------------------------------------------------------- toasts

type Toast = { id: number; text: string; error?: boolean };
const ToastCtx = createContext<(text: string, error?: boolean) => void>(() => {});

export function ToastProvider({ children }: { children: ReactNode }) {
  const [toasts, setToasts] = useState<Toast[]>([]);
  const push = useCallback((text: string, error?: boolean) => {
    const id = Date.now() + Math.random();
    setToasts((t) => [...t, { id, text, error }]);
    setTimeout(() => setToasts((t) => t.filter((x) => x.id !== id)), error ? 6000 : 3500);
  }, []);
  return (
    <ToastCtx.Provider value={push}>
      {children}
      <div className="toast-wrap" role="status" aria-live="polite">
        {toasts.map((t) => (
          <div key={t.id} className={`toast ${t.error ? "error" : ""}`}>
            {t.text}
          </div>
        ))}
      </div>
    </ToastCtx.Provider>
  );
}

export function useToast() {
  return useContext(ToastCtx);
}

/** Run an action and show its error (if any) as a toast. */
export function useAction() {
  const toast = useToast();
  return useCallback(
    async (fn: () => unknown, ok?: string) => {
      try {
        await fn();
        if (ok) toast(ok);
        return true;
      } catch (e) {
        toast((e as Error).message, true);
        return false;
      }
    },
    [toast],
  );
}

export function SyncBadge({ state }: { state: string }) {
  const map: Record<string, [string, string]> = {
    idle: ["ok", "Up to date"],
    syncing: ["accent", "Syncing"],
    conflict: ["warn", "Conflict"],
    error: ["bad", "Error"],
    paused: ["", "Paused"],
  };
  const [tone, label] = map[state] ?? ["", state];
  return <span className={`badge ${tone}`}>{label}</span>;
}
