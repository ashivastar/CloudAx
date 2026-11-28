import type { ConnectionPath, Platform, Presence } from "./protocol";

export function bytes(n: number): string {
  if (!Number.isFinite(n) || n <= 0) return "0 B";
  const u = ["B", "KB", "MB", "GB", "TB"];
  const i = Math.min(u.length - 1, Math.floor(Math.log(n) / Math.log(1024)));
  const v = n / 1024 ** i;
  return `${v >= 100 || i === 0 ? v.toFixed(0) : v.toFixed(1)} ${u[i]}`;
}

export function ago(ts: number | null | undefined): string {
  if (!ts) return "never";
  const s = Math.round((Date.now() - ts) / 1000);
  if (s < 10) return "just now";
  if (s < 60) return `${s}s ago`;
  const m = Math.round(s / 60);
  if (m < 60) return `${m} min ago`;
  const h = Math.round(m / 60);
  if (h < 24) return `${h} h ago`;
  const d = Math.round(h / 24);
  return `${d} d ago`;
}

export function eta(remainingBytes: number, bps: number): string {
  if (bps <= 0) return "—";
  const s = Math.ceil(remainingBytes / bps);
  if (s < 60) return `${s}s left`;
  const m = Math.floor(s / 60);
  return `${m}m ${s % 60}s left`;
}

export const PATH_LABEL: Record<ConnectionPath, string> = {
  lan: "Local network",
  "direct-ipv6": "Direct · IPv6",
  "direct-ipv4": "Direct · IPv4",
  "hole-punched": "Direct · NAT traversal",
  relay: "Relay (encrypted)",
  none: "No route",
};

export const PLATFORM_LABEL: Record<Platform, string> = {
  windows: "Windows",
  android: "Android",
  chromeos: "ChromeOS",
  web: "Web",
};

export const PRESENCE_LABEL: Record<Presence, string> = {
  online: "Online",
  idle: "Idle",
  offline: "Offline",
};

export function uid(prefix = ""): string {
  const a = new Uint8Array(8);
  crypto.getRandomValues(a);
  return prefix + Array.from(a, (b) => b.toString(16).padStart(2, "0")).join("");
}

export function joinPath(parent: string, name: string): string {
  return parent === "/" ? `/${name}` : `${parent}/${name}`;
}

export function validName(name: string): string | null {
  const n = name.trim();
  if (!n) return "Name cannot be empty";
  if (n === "." || n === "..") return "Invalid name";
  if (/[\\/:*?"<>|\u0000-\u001f]/.test(n)) return 'Name cannot contain \\ / : * ? " < > |';
  if (n.length > 200) return "Name is too long";
  return null;
}
