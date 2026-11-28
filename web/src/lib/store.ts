"use client";

/**
 * CloudAx web state + DEMO backend.
 *
 * There is no coordination server or native app yet, so this module plays
 * their role: it keeps devices/folders/files/transfers in localStorage and
 * simulates transfer progress. Every mutation is a named action, so the real
 * client (HTTPS + WebSocket to connect.axaption.com, WebRTC to devices) can
 * replace the internals later without touching the UI.
 *
 * What is REAL even in demo mode: the browser's WebCrypto identity, SHA-256
 * integrity hashes of uploaded files, and downloading files you uploaded in
 * this tab. Everything about remote devices is simulated.
 */

import { useSyncExternalStore } from "react";
import type {
  ConnectionPath,
  Device,
  FileEntry,
  Notice,
  Permission,
  Session,
  SharedFolder,
  SyncJob,
  Transfer,
} from "./protocol";
import { joinPath, uid, validName } from "./format";
import { sha256Hex } from "./identity";

export type Theme = "dark" | "light" | "system";

export interface State {
  ready: boolean;
  session: Session | null;
  devices: Device[];
  folders: SharedFolder[];
  files: FileEntry[];
  transfers: Transfer[];
  sync: SyncJob[];
  notices: Notice[];
  theme: Theme;
}

const KEY = "cloudax.demo.v1";
export const THEME_KEY = "cloudax.theme";
/** Browser uploads are for small/medium files; big transfers belong to the native apps. */
export const WEB_UPLOAD_LIMIT = 512 * 1024 * 1024;

const EMPTY: State = {
  ready: false,
  session: null,
  devices: [],
  folders: [],
  files: [],
  transfers: [],
  sync: [],
  notices: [],
  theme: "system",
};

let state: State = EMPTY;
const listeners = new Set<() => void>();
/** File contents uploaded in this tab (kept in memory only). */
const blobs = new Map<string, Blob>();
let ticker: ReturnType<typeof setInterval> | null = null;

// ---------------------------------------------------------------- seed data

function seed(): Omit<State, "ready" | "session" | "theme"> {
  const now = Date.now();
  const min = 60_000;
  const devices: Device[] = [
    {
      id: "dev-win",
      name: "Studio PC",
      platform: "windows",
      os: "Windows 11 Pro 24H2",
      appVersion: "0.1.0",
      presence: "online",
      path: "lan",
      quality: 96,
      latencyMs: 3,
      localIp: "192.168.1.20",
      publicEndpoint: null,
      lastSeen: now,
      authorized: true,
      fingerprint: "8F2A-11C9-7D04-E6B3-0A5F-92CE-4471-B8D0",
      permissions: ["files.read", "files.write", "files.delete", "sync.view", "diagnostics"],
      pairedAt: now - 20 * 24 * 60 * min,
    },
    {
      id: "dev-android",
      name: "Pixel Phone",
      platform: "android",
      os: "Android 16",
      appVersion: "0.1.0",
      presence: "online",
      path: "hole-punched",
      quality: 71,
      latencyMs: 48,
      localIp: null,
      publicEndpoint: "[2409:40c2:1a::7f]:41641",
      lastSeen: now,
      authorized: true,
      fingerprint: "C3E0-5B12-9A77-04DF-6E28-B1A4-D903-7C5E",
      permissions: ["files.read", "files.write", "sync.view"],
      pairedAt: now - 12 * 24 * 60 * min,
    },
    {
      id: "dev-chromebox",
      name: "HP Chromebox G3",
      platform: "chromeos",
      os: "ChromeOS · Debian 12 (Crostini)",
      appVersion: "0.1.0",
      presence: "offline",
      path: "none",
      quality: 0,
      latencyMs: null,
      localIp: "192.168.1.34",
      publicEndpoint: null,
      lastSeen: now - 3 * 60 * min,
      authorized: true,
      fingerprint: "17AB-E940-3C6D-58F1-A20E-9B7C-46D3-E185",
      permissions: ["files.read", "sync.view", "diagnostics"],
      pairedAt: now - 9 * 24 * 60 * min,
    },
    {
      id: "dev-laptop",
      name: "Office Laptop",
      platform: "windows",
      os: "Windows 10 Pro 22H2",
      appVersion: "0.1.0",
      presence: "online",
      path: "relay",
      quality: 52,
      latencyMs: 112,
      localIp: null,
      publicEndpoint: "100.72.14.9 (CGNAT)",
      lastSeen: now,
      authorized: false,
      fingerprint: "5D90-AA31-F27C-0E84-C6B5-1F49-83DA-27E0",
      permissions: [],
      pairedAt: now - 2 * min,
    },
  ];

  const folders: SharedFolder[] = [
    { id: "f-win-docs", deviceId: "dev-win", name: "Documents", path: "C:\\Users\\Axaption\\Documents", webAccess: true, readOnly: false },
    { id: "f-win-proj", deviceId: "dev-win", name: "Projects", path: "D:\\Projects", webAccess: true, readOnly: false },
    { id: "f-win-media", deviceId: "dev-win", name: "Media", path: "E:\\Media", webAccess: false, readOnly: true },
    { id: "f-and-cam", deviceId: "dev-android", name: "Camera", path: "/storage/emulated/0/DCIM/Camera", webAccess: true, readOnly: true },
    { id: "f-and-dl", deviceId: "dev-android", name: "Download", path: "/storage/emulated/0/Download", webAccess: true, readOnly: false },
    { id: "f-cb-share", deviceId: "dev-chromebox", name: "Shared", path: "/home/axaption/CloudAx", webAccess: true, readOnly: false },
  ];

  const f = (folderId: string, parentPath: string, name: string, kind: "file" | "dir", size: number, ageMin: number): FileEntry => ({
    id: uid("file-"),
    folderId,
    parentPath,
    name,
    kind,
    size,
    modified: now - ageMin * min,
  });
  const MB = 1024 * 1024;
  const files: FileEntry[] = [
    f("f-win-docs", "/", "Invoices", "dir", 0, 400),
    f("f-win-docs", "/", "Contracts", "dir", 0, 9000),
    f("f-win-docs", "/", "Axaption business plan.docx", "file", 2.4 * MB, 1200),
    f("f-win-docs", "/", "GST return Q2.pdf", "file", 860 * 1024, 3000),
    f("f-win-docs", "/", "notes.txt", "file", 4200, 30),
    f("f-win-docs", "/Invoices", "INV-2026-101.pdf", "file", 220 * 1024, 400),
    f("f-win-docs", "/Invoices", "INV-2026-102.pdf", "file", 231 * 1024, 300),
    f("f-win-docs", "/Contracts", "Hosting agreement.pdf", "file", 1.1 * MB, 9000),
    f("f-win-proj", "/", "CloudAx", "dir", 0, 15),
    f("f-win-proj", "/", "website", "dir", 0, 2000),
    f("f-win-proj", "/CloudAx", "README.md", "file", 9800, 15),
    f("f-win-proj", "/CloudAx", "design.fig", "file", 34 * MB, 600),
    f("f-and-cam", "/", "IMG_20261120_181203.jpg", "file", 4.2 * MB, 11000),
    f("f-and-cam", "/", "IMG_20261124_090511.jpg", "file", 3.8 * MB, 6000),
    f("f-and-cam", "/", "VID_20261126_201734.mp4", "file", 182 * MB, 2500),
    f("f-and-dl", "/", "boarding-pass.pdf", "file", 140 * 1024, 900),
    f("f-and-dl", "/", "CloudAx-0.1.0.apk", "file", 18 * MB, 60),
    f("f-cb-share", "/", "backup-2026-11.tar.zst", "file", 1.6 * 1024 * MB, 4000),
    f("f-cb-share", "/", "scripts", "dir", 0, 9000),
  ];

  const sync: SyncJob[] = [
    { id: "s-docs", name: "Documents ↔ Phone", deviceIds: ["dev-win", "dev-android"], folderPath: "Documents", state: "idle", lastSync: now - 6 * min, pendingFiles: 0, conflicts: 0, totalFiles: 1284 },
    { id: "s-proj", name: "Projects backup", deviceIds: ["dev-win", "dev-chromebox"], folderPath: "Projects", state: "error", lastSync: now - 190 * min, pendingFiles: 37, conflicts: 0, totalFiles: 9421 },
    { id: "s-cam", name: "Camera upload", deviceIds: ["dev-android", "dev-win"], folderPath: "DCIM/Camera", state: "conflict", lastSync: now - 25 * min, pendingFiles: 2, conflicts: 2, totalFiles: 3310 },
  ];

  const notices: Notice[] = [
    { id: uid("n-"), time: now - 2 * min, level: "warn", text: "Office Laptop requested pairing — verify its fingerprint, then authorize it.", read: false },
    { id: uid("n-"), time: now - 25 * min, level: "warn", text: "Camera upload: 2 files changed on both devices (conflict).", read: false },
    { id: uid("n-"), time: now - 180 * min, level: "error", text: "HP Chromebox G3 went offline. Projects backup is paused until it returns.", read: true },
  ];

  return { devices, folders, files, transfers: [], sync, notices };
}

// ---------------------------------------------------------------- core

function persist() {
  try {
    const { ready: _r, ...rest } = state;
    localStorage.setItem(KEY, JSON.stringify(rest));
    localStorage.setItem(THEME_KEY, state.theme);
  } catch {
    /* storage full or disabled — keep running in memory */
  }
}

function set(fn: (s: State) => Partial<State>) {
  state = { ...state, ...fn(state) };
  persist();
  listeners.forEach((l) => l());
}

function init() {
  if (state.ready || typeof window === "undefined") return;
  let loaded: Partial<State> | null = null;
  try {
    const raw = localStorage.getItem(KEY);
    if (raw) loaded = JSON.parse(raw);
  } catch {
    loaded = null;
  }
  const base = loaded?.devices ? (loaded as State) : { ...EMPTY, ...seed() };
  // Transfers that were running when the tab closed can't continue: their bytes lived in memory.
  const transfers = (base.transfers ?? []).map((t) =>
    t.state === "active" || t.state === "queued" || t.state === "hashing"
      ? { ...t, state: "failed" as const, error: "Interrupted — the browser tab was closed", bytesPerSec: 0 }
      : t,
  );
  state = { ...EMPTY, ...base, transfers, ready: true };
  if (state.session && state.session.expiresAt < Date.now()) state.session = null;
  ticker = setInterval(tick, 400);
}

function subscribe(l: () => void) {
  listeners.add(l);
  return () => listeners.delete(l);
}

function getSnapshot(): State {
  init();
  return state;
}

export function useStore<T>(select: (s: State) => T): T {
  return useSyncExternalStore(
    subscribe,
    () => select(getSnapshot()),
    () => select(EMPTY),
  );
}

export function getState(): State {
  return getSnapshot();
}

// ---------------------------------------------------------------- simulation

const SPEED: Record<ConnectionPath, number> = {
  lan: 45 * 1024 * 1024,
  "direct-ipv6": 9 * 1024 * 1024,
  "direct-ipv4": 8 * 1024 * 1024,
  "hole-punched": 6 * 1024 * 1024,
  relay: 1.5 * 1024 * 1024,
  none: 0,
};

let lastTick = Date.now();
let lastJitter = 0;

function tick() {
  const now = Date.now();
  const dt = (now - lastTick) / 1000;
  lastTick = now;
  const hasActive = state.transfers.some((t) => t.state === "active");
  const jitter = now - lastJitter > 5000;
  if (!hasActive && !jitter) return;

  const finished: Transfer[] = [];
  let devices = state.devices;
  if (jitter) {
    lastJitter = now;
    devices = devices.map((d) => {
      if (d.presence === "offline" || d.latencyMs == null) return d;
      const base = d.path === "lan" ? 3 : d.path === "relay" ? 110 : 45;
      const latencyMs = Math.max(1, Math.round(base + (Math.random() - 0.5) * base * 0.4));
      const quality = Math.max(5, Math.min(100, Math.round(d.quality + (Math.random() - 0.5) * 6)));
      return { ...d, latencyMs, quality, lastSeen: now };
    });
  }

  const transfers = state.transfers.map((t) => {
    if (t.state !== "active") return t;
    const dev = devices.find((d) => d.id === t.deviceId);
    if (!dev || dev.presence === "offline") {
      return { ...t, state: "failed" as const, bytesPerSec: 0, error: "Device went offline" };
    }
    const bps = SPEED[t.path] * (0.75 + Math.random() * 0.5);
    const transferred = Math.min(t.size, t.transferred + bps * dt);
    if (transferred >= t.size) {
      const done = { ...t, transferred: t.size, bytesPerSec: 0, state: "done" as const, finishedAt: now };
      finished.push(done);
      return done;
    }
    return { ...t, transferred, bytesPerSec: bps };
  });

  set(() => ({ devices, transfers }));
  finished.forEach(onTransferDone);
}

function notify(level: Notice["level"], text: string) {
  set((s) => ({ notices: [{ id: uid("n-"), time: Date.now(), level, text, read: false }, ...s.notices].slice(0, 50) }));
  if (level !== "info" && typeof Notification !== "undefined" && Notification.permission === "granted" && document.hidden) {
    new Notification("CloudAx", { body: text, icon: "/icon.svg" });
  }
}

function onTransferDone(t: Transfer) {
  const dev = state.devices.find((d) => d.id === t.deviceId);
  if (t.direction === "upload") {
    const entry: FileEntry = {
      id: t.fileId ?? uid("file-"),
      folderId: t.folderId,
      parentPath: t.parentPath,
      name: t.fileName,
      kind: "file",
      size: t.size,
      modified: Date.now(),
      sha256: t.sha256,
    };
    set((s) => ({
      files: [...s.files.filter((f) => !(f.folderId === t.folderId && f.parentPath === t.parentPath && f.name === t.fileName)), entry],
    }));
    notify("info", `Uploaded ${t.fileName} to ${dev?.name ?? "device"}.`);
  } else {
    const blob =
      (t.fileId && blobs.get(t.fileId)) ||
      new Blob(
        [
          `CloudAx demo download\n\nFile: ${t.fileName}\nFrom: ${dev?.name}\n\n` +
            "This is placeholder content. In the real product the bytes come from the\n" +
            "CloudAx native app on that device over an end-to-end encrypted connection.\n",
        ],
        { type: "text/plain" },
      );
    const real = !!(t.fileId && blobs.get(t.fileId));
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = real ? t.fileName : `${t.fileName}.demo.txt`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 10_000);
    notify("info", `Downloaded ${t.fileName} from ${dev?.name ?? "device"}.`);
  }
}

// ---------------------------------------------------------------- helpers

export function can(device: Device | undefined, p: Permission): boolean {
  return !!device && device.authorized && device.permissions.includes(p);
}

function deviceOf(deviceId: string) {
  return state.devices.find((d) => d.id === deviceId);
}

function assertReachable(device: Device | undefined) {
  if (!device) throw new Error("Device not found");
  if (!device.authorized) throw new Error("This device is not authorized yet");
  if (device.presence === "offline")
    throw new Error(`${device.name} is offline. The CloudAx app must be running on it to access its files.`);
}

function updateTransfer(id: string, patch: Partial<Transfer>) {
  set((s) => ({ transfers: s.transfers.map((t) => (t.id === id ? { ...t, ...patch } : t)) }));
}

// ---------------------------------------------------------------- actions

export const actions = {
  // --- auth (demo: no server yet)
  loginDemo(name: string, email: string) {
    const now = Date.now();
    set(() => ({
      session: {
        user: { name: name || "Axaption", email: email || "owner@axaption.com" },
        webDeviceId: uid("web-"),
        issuedAt: now,
        expiresAt: now + 12 * 60 * 60 * 1000,
      },
    }));
  },
  logout() {
    set(() => ({ session: null }));
  },
  resetDemo() {
    blobs.clear();
    set((s) => ({ ...seed(), session: s.session }));
  },
  setTheme(theme: Theme) {
    set(() => ({ theme }));
  },

  // --- devices
  renameDevice(id: string, name: string) {
    const err = validName(name);
    if (err) throw new Error(err);
    set((s) => ({ devices: s.devices.map((d) => (d.id === id ? { ...d, name: name.trim() } : d)) }));
  },
  authorizeDevice(id: string) {
    set((s) => ({
      devices: s.devices.map((d) => (d.id === id ? { ...d, authorized: true, permissions: ["files.read", "sync.view"] } : d)),
    }));
    notify("info", `${deviceOf(id)?.name} authorized with read-only access.`);
  },
  revokeDevice(id: string) {
    const name = deviceOf(id)?.name;
    set((s) => ({
      devices: s.devices.filter((d) => d.id !== id),
      folders: s.folders.filter((f) => f.deviceId !== id),
      files: s.files.filter((f) => s.folders.find((fo) => fo.id === f.folderId)?.deviceId !== id),
      transfers: s.transfers.map((t) => (t.deviceId === id && t.state === "active" ? { ...t, state: "canceled" as const } : t)),
      sync: s.sync.map((j) => ({ ...j, deviceIds: j.deviceIds.filter((d) => d !== id) })).filter((j) => j.deviceIds.length > 1),
    }));
    notify("warn", `${name} was revoked. Its keys are no longer trusted.`);
  },
  setPermission(id: string, p: Permission, on: boolean) {
    set((s) => ({
      devices: s.devices.map((d) =>
        d.id === id
          ? { ...d, permissions: on ? Array.from(new Set([...d.permissions, p])) : d.permissions.filter((x) => x !== p) }
          : d,
      ),
    }));
  },
  /** Demo: pairing code typed in the browser, as shown by a native app. */
  pairWithCode(code: string, name: string) {
    const clean = code.toUpperCase().replace(/[^A-Z0-9]/g, "");
    if (clean.length !== 8) throw new Error("Pairing codes have 8 characters, like K7QD-29XF");
    const fp = Array.from(crypto.getRandomValues(new Uint8Array(16)), (b) => b.toString(16).padStart(2, "0").toUpperCase())
      .join("")
      .match(/.{4}/g)!
      .join("-");
    const device: Device = {
      id: uid("dev-"),
      name: name.trim() || "New device",
      platform: "windows",
      os: "Pending first report",
      appVersion: "0.1.0",
      presence: "online",
      path: "hole-punched",
      quality: 64,
      latencyMs: 40,
      localIp: null,
      publicEndpoint: null,
      lastSeen: Date.now(),
      authorized: false,
      fingerprint: fp,
      permissions: [],
      pairedAt: Date.now(),
    };
    set((s) => ({ devices: [...s.devices, device] }));
    notify("info", `Paired with ${device.name}. Compare the fingerprint, then authorize it.`);
    return device;
  },

  // --- shared folders
  setWebAccess(folderId: string, on: boolean) {
    set((s) => ({ folders: s.folders.map((f) => (f.id === folderId ? { ...f, webAccess: on } : f)) }));
  },

  // --- files
  createFolder(folderId: string, parentPath: string, name: string) {
    const folder = state.folders.find((f) => f.id === folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.write") || folder?.readOnly) throw new Error("You don't have write access here");
    const err = validName(name);
    if (err) throw new Error(err);
    if (state.files.some((f) => f.folderId === folderId && f.parentPath === parentPath && f.name === name.trim()))
      throw new Error("Something with that name already exists");
    set((s) => ({
      files: [...s.files, { id: uid("file-"), folderId, parentPath, name: name.trim(), kind: "dir", size: 0, modified: Date.now() }],
    }));
  },
  renameEntry(fileId: string, name: string) {
    const entry = state.files.find((f) => f.id === fileId);
    if (!entry) throw new Error("File not found");
    const folder = state.folders.find((f) => f.id === entry.folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.write") || folder?.readOnly) throw new Error("You don't have write access here");
    const err = validName(name);
    if (err) throw new Error(err);
    const n = name.trim();
    if (state.files.some((f) => f.id !== fileId && f.folderId === entry.folderId && f.parentPath === entry.parentPath && f.name === n))
      throw new Error("Something with that name already exists");
    const oldPath = joinPath(entry.parentPath, entry.name);
    const newPath = joinPath(entry.parentPath, n);
    set((s) => ({
      files: s.files.map((f) => {
        if (f.id === fileId) return { ...f, name: n, modified: Date.now() };
        if (entry.kind === "dir" && f.folderId === entry.folderId && (f.parentPath === oldPath || f.parentPath.startsWith(oldPath + "/")))
          return { ...f, parentPath: newPath + f.parentPath.slice(oldPath.length) };
        return f;
      }),
    }));
  },
  moveEntry(fileId: string, targetParent: string) {
    const entry = state.files.find((f) => f.id === fileId);
    if (!entry) throw new Error("File not found");
    const folder = state.folders.find((f) => f.id === entry.folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.write") || folder?.readOnly) throw new Error("You don't have write access here");
    const oldPath = joinPath(entry.parentPath, entry.name);
    if (entry.kind === "dir" && (targetParent === oldPath || targetParent.startsWith(oldPath + "/")))
      throw new Error("A folder can't be moved into itself");
    if (state.files.some((f) => f.folderId === entry.folderId && f.parentPath === targetParent && f.name === entry.name))
      throw new Error("The destination already has an item with that name");
    const newPath = joinPath(targetParent, entry.name);
    set((s) => ({
      files: s.files.map((f) => {
        if (f.id === fileId) return { ...f, parentPath: targetParent };
        if (entry.kind === "dir" && f.folderId === entry.folderId && (f.parentPath === oldPath || f.parentPath.startsWith(oldPath + "/")))
          return { ...f, parentPath: newPath + f.parentPath.slice(oldPath.length) };
        return f;
      }),
    }));
  },
  deleteEntry(fileId: string) {
    const entry = state.files.find((f) => f.id === fileId);
    if (!entry) return;
    const folder = state.folders.find((f) => f.id === entry.folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.delete") || folder?.readOnly) throw new Error("You don't have delete permission here");
    const p = joinPath(entry.parentPath, entry.name);
    set((s) => ({
      files: s.files.filter(
        (f) => f.id !== fileId && !(f.folderId === entry.folderId && (f.parentPath === p || f.parentPath.startsWith(p + "/"))),
      ),
    }));
    blobs.delete(fileId);
  },

  // --- transfers
  async upload(folderId: string, parentPath: string, file: File) {
    const folder = state.folders.find((f) => f.id === folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.write") || folder?.readOnly) throw new Error("You don't have write access here");
    if (file.size > WEB_UPLOAD_LIMIT)
      throw new Error(`${file.name} is larger than 512 MB. Use the CloudAx native app for large transfers.`);
    const fileId = uid("file-");
    const t: Transfer = {
      id: uid("tr-"),
      direction: "upload",
      deviceId: device!.id,
      folderId,
      parentPath,
      fileName: file.name,
      fileId,
      size: file.size,
      transferred: 0,
      bytesPerSec: 0,
      state: "hashing",
      path: device!.path,
      startedAt: Date.now(),
    };
    set((s) => ({ transfers: [t, ...s.transfers] }));
    try {
      const sha256 = await sha256Hex(file);
      blobs.set(fileId, file);
      const cur = state.transfers.find((x) => x.id === t.id);
      if (cur?.state === "hashing") updateTransfer(t.id, { sha256, state: "active" });
    } catch (e) {
      updateTransfer(t.id, { state: "failed", error: `Could not read file: ${(e as Error).message}` });
    }
  },
  download(fileId: string) {
    const entry = state.files.find((f) => f.id === fileId);
    if (!entry || entry.kind !== "file") throw new Error("Only files can be downloaded");
    const folder = state.folders.find((f) => f.id === entry.folderId);
    const device = deviceOf(folder?.deviceId ?? "");
    assertReachable(device);
    if (!can(device, "files.read")) throw new Error("You don't have read access here");
    const t: Transfer = {
      id: uid("tr-"),
      direction: "download",
      deviceId: device!.id,
      folderId: entry.folderId,
      parentPath: entry.parentPath,
      fileName: entry.name,
      fileId,
      size: blobs.get(fileId)?.size ?? entry.size,
      transferred: 0,
      bytesPerSec: 0,
      state: "active",
      path: device!.path,
      startedAt: Date.now(),
      sha256: entry.sha256,
    };
    set((s) => ({ transfers: [t, ...s.transfers] }));
  },
  pauseTransfer(id: string) {
    updateTransfer(id, { state: "paused", bytesPerSec: 0 });
  },
  resumeTransfer(id: string) {
    const t = state.transfers.find((x) => x.id === id);
    if (!t) return;
    if (t.state === "failed" && t.direction === "upload" && !(t.fileId && blobs.has(t.fileId))) {
      throw new Error("The original file is no longer in this tab. Choose it again to re-upload.");
    }
    assertReachable(deviceOf(t.deviceId));
    // Resume continues from the last confirmed byte offset.
    updateTransfer(id, { state: "active", error: undefined, path: deviceOf(t.deviceId)!.path });
  },
  cancelTransfer(id: string) {
    updateTransfer(id, { state: "canceled", bytesPerSec: 0 });
  },
  clearFinishedTransfers() {
    set((s) => ({ transfers: s.transfers.filter((t) => !["done", "canceled", "failed"].includes(t.state)) }));
  },

  // --- sync (status only; the engine runs in the native apps)
  toggleSyncPause(id: string) {
    set((s) => ({
      sync: s.sync.map((j) => (j.id === id ? { ...j, state: j.state === "paused" ? "idle" : "paused" } : j)),
    }));
  },
  resolveConflictsKeepBoth(id: string) {
    set((s) => ({
      sync: s.sync.map((j) =>
        j.id === id ? { ...j, state: "idle", conflicts: 0, pendingFiles: 0, lastSync: Date.now(), totalFiles: j.totalFiles + j.conflicts } : j,
      ),
    }));
    notify("info", "Conflicts resolved: both versions were kept (renamed with device suffix).");
  },
  retrySync(id: string) {
    const job = state.sync.find((j) => j.id === id);
    if (!job) return;
    const offline = job.deviceIds.map(deviceOf).filter((d) => !d || d.presence === "offline");
    if (offline.length) throw new Error(`${offline.map((d) => d?.name ?? "A device").join(", ")} is offline — sync will resume automatically when it reconnects.`);
    set((s) => ({ sync: s.sync.map((j) => (j.id === id ? { ...j, state: "syncing" } : j)) }));
    setTimeout(() => {
      set((s) => ({ sync: s.sync.map((j) => (j.id === id ? { ...j, state: "idle", pendingFiles: 0, lastSync: Date.now() } : j)) }));
    }, 2500);
  },

  // --- notices
  markNoticesRead() {
    set((s) => ({ notices: s.notices.map((n) => ({ ...n, read: true })) }));
  },
};

export function stopTicker() {
  if (ticker) clearInterval(ticker);
}
