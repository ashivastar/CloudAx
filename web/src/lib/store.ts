"use client";

/**
 * CloudAx web state — REAL data only.
 *
 * Every device shown here is a CloudAx native app this browser paired with.
 * The browser talks to it through its local agent API (see ./agent.ts):
 * device status, shared folders, file listings, uploads and downloads all
 * come from the real device. Nothing is simulated.
 *
 * Persisted in localStorage: paired links (agent URL + bearer token + last
 * known device info), notifications, finished transfer history, theme.
 */

import { useSyncExternalStore } from "react";
import type { Device, FileEntry, Notice, SharedFolder, SyncJob, Transfer } from "./protocol";
import { agent, AgentError, DEFAULT_AGENT_URL } from "./agent";
import { joinPath, uid, validName } from "./format";
import { getWebIdentity, sha256Hex } from "./identity";

export type Theme = "dark" | "light" | "system";

export interface Link {
  deviceId: string;
  agentUrl: string;
  token: string;
  clientId: string;
  pairedAt: number;
  lastDevice: Device;
}

export interface DirStatus {
  loading: boolean;
  error?: string;
  loadedAt?: number;
}

export interface State {
  ready: boolean;
  links: Link[];
  devices: Device[];
  /** Per device: why the last poll failed ("" when fine). */
  deviceErrors: Record<string, string>;
  folders: SharedFolder[];
  files: FileEntry[];
  dirs: Record<string, DirStatus>;
  transfers: Transfer[];
  sync: SyncJob[]; // filled once the native sync engine exists
  notices: Notice[];
  theme: Theme;
}

const KEY = "cloudax.v2";
export const THEME_KEY = "cloudax.theme";
/** The browser hashes the whole file in memory before sending; keep it to sizes browsers handle well. */
export const WEB_UPLOAD_LIMIT = 1024 * 1024 * 1024;
const POLL_MS = 5000;

const EMPTY: State = {
  ready: false,
  links: [],
  devices: [],
  deviceErrors: {},
  folders: [],
  files: [],
  dirs: {},
  transfers: [],
  sync: [],
  notices: [],
  theme: "system",
};

let state: State = EMPTY;
const listeners = new Set<() => void>();
const aborts = new Map<string, () => void>();

// ---------------------------------------------------------------- core

function persist() {
  try {
    const keep = {
      links: state.links,
      notices: state.notices,
      transfers: state.transfers.filter((t) => t.state === "done" || t.state === "failed" || t.state === "canceled").slice(0, 100),
      theme: state.theme,
    };
    localStorage.setItem(KEY, JSON.stringify(keep));
    localStorage.setItem(THEME_KEY, state.theme);
  } catch {
    /* storage unavailable */
  }
}

function set(fn: (s: State) => Partial<State>) {
  state = { ...state, ...fn(state) };
  persist();
  listeners.forEach((l) => l());
}

function init() {
  if (state.ready || typeof window === "undefined") return;
  let saved: Partial<State> = {};
  try {
    saved = JSON.parse(localStorage.getItem(KEY) ?? "{}");
  } catch {
    saved = {};
  }
  // Old demo data from v1 is discarded on purpose.
  try {
    localStorage.removeItem("cloudax.demo.v1");
  } catch {
    /* ignore */
  }
  const links = (saved.links ?? []).filter((l) => l && l.token && l.agentUrl && l.lastDevice);
  state = {
    ...EMPTY,
    ready: true,
    links,
    devices: links.map((l) => ({ ...l.lastDevice, presence: "offline" as const, latencyMs: null })),
    notices: saved.notices ?? [],
    transfers: saved.transfers ?? [],
    theme: saved.theme ?? "system",
  };
  void pollAll();
  setInterval(() => void pollAll(), POLL_MS);
  document.addEventListener("visibilitychange", () => {
    if (!document.hidden) void pollAll();
  });
}

function subscribe(l: () => void) {
  listeners.add(l);
  return () => listeners.delete(l);
}

function getSnapshot(): State {
  init();
  return state;
}

/** `select` must return a value already in the state (no new arrays/objects), or memoize in the caller. */
export function useStore<T>(select: (s: State) => T): T {
  return useSyncExternalStore(subscribe, () => select(getSnapshot()), () => select(EMPTY));
}

export function getState(): State {
  return getSnapshot();
}

function notify(level: Notice["level"], text: string) {
  set((s) => ({ notices: [{ id: uid("n-"), time: Date.now(), level, text, read: false }, ...s.notices].slice(0, 50) }));
  if (level !== "info" && typeof Notification !== "undefined" && Notification.permission === "granted" && document.hidden) {
    new Notification("CloudAx", { body: text, icon: "/icon.svg" });
  }
}

// ---------------------------------------------------------------- polling

let polling = false;

async function pollAll() {
  if (polling) return;
  polling = true;
  try {
    await Promise.all(state.links.map(pollOne));
  } finally {
    polling = false;
  }
}

async function pollOne(link: Link) {
  const before = state.devices.find((d) => d.id === link.deviceId);
  const t0 = performance.now();
  try {
    const dev = await agent.device(link.agentUrl, link.token);
    const latencyMs = Math.max(1, Math.round(performance.now() - t0));
    const device: Device = { ...dev, id: link.deviceId, presence: "online", latencyMs, lastSeen: Date.now() };
    let folders: SharedFolder[] = [];
    try {
      folders = await agent.folders(link.agentUrl, link.token);
    } catch {
      folders = state.folders.filter((f) => f.deviceId === link.deviceId);
    }
    if (before && before.presence === "offline") notify("info", `${device.name} is back online.`);
    set((s) => ({
      devices: s.devices.map((d) => (d.id === link.deviceId ? device : d)),
      deviceErrors: { ...s.deviceErrors, [link.deviceId]: "" },
      links: s.links.map((l) => (l.deviceId === link.deviceId ? { ...l, lastDevice: device } : l)),
      folders: [...s.folders.filter((f) => f.deviceId !== link.deviceId), ...folders.map((f) => ({ ...f, deviceId: link.deviceId }))],
    }));
  } catch (e) {
    const err = e as AgentError;
    const revoked = err.status === 401;
    if (before && before.presence !== "offline" && !revoked) notify("warn", `${before.name} went offline.`);
    if (revoked && before?.authorized) notify("error", `${before.name} revoked this browser's access.`);
    set((s) => ({
      devices: s.devices.map((d) =>
        d.id === link.deviceId
          ? { ...d, presence: revoked ? "online" : "offline", latencyMs: null, authorized: !revoked, permissions: revoked ? [] : d.permissions }
          : d,
      ),
      deviceErrors: { ...s.deviceErrors, [link.deviceId]: revoked ? "This device revoked access. Remove it and pair again." : err.message },
    }));
  }
}

// ---------------------------------------------------------------- helpers

export function can(device: Device | undefined, p: Device["permissions"][number]): boolean {
  return !!device && device.authorized && device.permissions.includes(p);
}

export const dirKey = (folderId: string, path: string) => `${folderId}|${path}`;

function ctx(folderId: string) {
  const folder = state.folders.find((f) => f.id === folderId);
  if (!folder) throw new Error("Shared folder not found");
  const link = state.links.find((l) => l.deviceId === folder.deviceId);
  if (!link) throw new Error("Device is not paired");
  const device = state.devices.find((d) => d.id === folder.deviceId);
  if (device?.presence === "offline") throw new Error(`${device.name} is offline. Start the CloudAx app on it.`);
  return { folder, link, device };
}

function entryById(fileId: string) {
  const e = state.files.find((f) => f.id === fileId);
  if (!e) throw new Error("File not found — refresh the folder");
  return e;
}

function updateTransfer(id: string, patch: Partial<Transfer>) {
  set((s) => ({ transfers: s.transfers.map((t) => (t.id === id ? { ...t, ...patch } : t)) }));
}

function browserName() {
  const ua = navigator.userAgent;
  const browser = /Edg\//.test(ua) ? "Edge" : /Chrome\//.test(ua) ? "Chrome" : /Firefox\//.test(ua) ? "Firefox" : /Safari\//.test(ua) ? "Safari" : "Browser";
  const os = /Windows/.test(ua) ? "Windows" : /Android/.test(ua) ? "Android" : /CrOS/.test(ua) ? "ChromeOS" : /Mac/.test(ua) ? "macOS" : "Linux";
  return `${browser} on ${os} (web panel)`;
}

function addLink(base: string, token: string, clientId: string, dev: Device) {
  const device: Device = { ...dev, presence: "online", lastSeen: Date.now() };
  const link: Link = { deviceId: device.id, agentUrl: base, token, clientId, pairedAt: Date.now(), lastDevice: device };
  set((s) => ({
    links: [...s.links.filter((l) => l.deviceId !== device.id), link],
    devices: [...s.devices.filter((d) => d.id !== device.id), device],
  }));
  notify("info", `Paired with ${device.name}. This browser has read-only access until you allow more on that device.`);
  void pollOne(link);
  return device;
}

// ---------------------------------------------------------------- actions

export const actions = {
  setTheme(theme: Theme) {
    set(() => ({ theme }));
  },
  refresh() {
    void pollAll();
  },

  // --- pairing
  async probe(agentUrl: string) {
    return agent.info(agentUrl.replace(/\/+$/, ""));
  },
  async pair(agentUrl: string, code: string) {
    const base = agentUrl.replace(/\/+$/, "");
    const clean = code.toUpperCase().replace(/[^A-Z0-9]/g, "");
    if (clean.length !== 8) throw new Error("Pairing codes have 8 characters, like K7QD-29XF");
    const me = await getWebIdentity();
    const r = await agent.pair(base, { code: clean, name: browserName(), fingerprint: me.fingerprint });
    return addLink(base, r.token, r.clientId, r.device);
  },
  /** Pairs without a code: the PC shows the request and the user accepts it there (or on a browser allowed to manage pairing). */
  async requestPair(agentUrl: string, onWaiting?: () => void, cancelled?: () => boolean) {
    const base = agentUrl.replace(/\/+$/, "");
    const me = await getWebIdentity();
    const { id } = await agent.pairRequest(base, { name: browserName(), fingerprint: me.fingerprint, platform: "web" });
    onWaiting?.();
    const until = Date.now() + 130_000;
    while (Date.now() < until) {
      await new Promise((r) => setTimeout(r, 2000));
      if (cancelled?.()) throw new Error("Canceled");
      let st;
      try {
        st = await agent.pairStatus(base, id);
      } catch (e) {
        if ((e as AgentError).status === 404) break;
        continue;
      }
      if (st.state === "rejected") throw new Error("The PC rejected the request.");
      if (st.state === "accepted" && st.token && st.clientId && st.device) return addLink(base, st.token, st.clientId, st.device);
    }
    throw new Error("No answer from the PC (requests expire after 2 minutes).");
  },
  async forgetDevice(deviceId: string) {
    const link = state.links.find((l) => l.deviceId === deviceId);
    if (link) {
      try {
        await agent.unpair(link.agentUrl, link.token);
      } catch {
        /* device offline or already revoked — forget locally anyway */
      }
    }
    const name = state.devices.find((d) => d.id === deviceId)?.name ?? "Device";
    set((s) => {
      const folderIds = new Set(s.folders.filter((f) => f.deviceId === deviceId).map((f) => f.id));
      return {
        links: s.links.filter((l) => l.deviceId !== deviceId),
        devices: s.devices.filter((d) => d.id !== deviceId),
        folders: s.folders.filter((f) => f.deviceId !== deviceId),
        files: s.files.filter((f) => !folderIds.has(f.folderId)),
      };
    });
    notify("info", `${name} removed from this browser.`);
  },

  // --- files
  async loadDir(folderId: string, path: string) {
    const key = dirKey(folderId, path);
    set((s) => ({ dirs: { ...s.dirs, [key]: { ...s.dirs[key], loading: true, error: undefined } } }));
    try {
      const { link } = ctx(folderId);
      const list = await agent.list(link.agentUrl, link.token, folderId, path);
      set((s) => ({
        files: [...s.files.filter((f) => !(f.folderId === folderId && f.parentPath === path)), ...list],
        dirs: { ...s.dirs, [key]: { loading: false, loadedAt: Date.now() } },
      }));
    } catch (e) {
      set((s) => ({ dirs: { ...s.dirs, [key]: { ...s.dirs[key], loading: false, error: (e as Error).message } } }));
    }
  },
  async createFolder(folderId: string, parentPath: string, name: string) {
    const err = validName(name);
    if (err) throw new Error(err);
    const { link } = ctx(folderId);
    await agent.mkdir(link.agentUrl, link.token, folderId, parentPath, name.trim());
    await actions.loadDir(folderId, parentPath);
  },
  async renameEntry(fileId: string, name: string) {
    const err = validName(name);
    if (err) throw new Error(err);
    const e = entryById(fileId);
    const { link } = ctx(e.folderId);
    await agent.rename(link.agentUrl, link.token, e.folderId, joinPath(e.parentPath, e.name), name.trim());
    await actions.loadDir(e.folderId, e.parentPath);
  },
  async moveEntry(fileId: string, targetParent: string) {
    const e = entryById(fileId);
    const { link } = ctx(e.folderId);
    await agent.move(link.agentUrl, link.token, e.folderId, joinPath(e.parentPath, e.name), targetParent);
    await Promise.all([actions.loadDir(e.folderId, e.parentPath), actions.loadDir(e.folderId, targetParent)]);
  },
  async deleteEntry(fileId: string) {
    const e = entryById(fileId);
    const { link } = ctx(e.folderId);
    await agent.remove(link.agentUrl, link.token, e.folderId, joinPath(e.parentPath, e.name));
    await actions.loadDir(e.folderId, e.parentPath);
  },

  // --- transfers
  async upload(folderId: string, parentPath: string, file: File) {
    const { link, device, folder } = ctx(folderId);
    if (!can(device, "files.write")) throw new Error(`Uploading isn't allowed yet. Allow "Upload & edit" for this browser in the CloudAx app on ${device?.name}.`);
    if (folder.readOnly) throw new Error("This folder is read-only");
    if (file.size > WEB_UPLOAD_LIMIT) throw new Error(`${file.name} is larger than 1 GB. Use the CloudAx app for large files.`);
    const nameErr = validName(file.name);
    if (nameErr) throw new Error(`${file.name}: ${nameErr}`);
    const t: Transfer = {
      id: uid("tr-"),
      direction: "upload",
      deviceId: link.deviceId,
      folderId,
      parentPath,
      fileName: file.name,
      size: file.size,
      transferred: 0,
      bytesPerSec: 0,
      state: "hashing",
      path: device?.path ?? "lan",
      startedAt: Date.now(),
    };
    set((s) => ({ transfers: [t, ...s.transfers] }));
    let sha256: string;
    try {
      sha256 = await sha256Hex(file);
    } catch (e) {
      updateTransfer(t.id, { state: "failed", error: `Could not read the file: ${(e as Error).message}` });
      return;
    }
    if (state.transfers.find((x) => x.id === t.id)?.state === "canceled") return;
    updateTransfer(t.id, { state: "active", sha256 });
    let lastAt = performance.now(),
      lastBytes = 0;
    const job = agent.upload(link.agentUrl, link.token, { folder: folderId, path: parentPath, name: file.name, sha256 }, file, (sent) => {
      const now = performance.now();
      if (now - lastAt > 300) {
        const bps = ((sent - lastBytes) * 1000) / (now - lastAt);
        lastAt = now;
        lastBytes = sent;
        updateTransfer(t.id, { transferred: sent, bytesPerSec: bps });
      }
    });
    aborts.set(t.id, job.abort);
    try {
      const r = await job.done;
      updateTransfer(t.id, { state: "done", transferred: file.size, bytesPerSec: 0, finishedAt: Date.now(), sha256: r.sha256 || sha256 });
      notify("info", `Uploaded ${file.name} to ${device?.name}. Integrity verified by the device.`);
      void actions.loadDir(folderId, parentPath);
    } catch (e) {
      const err = e as AgentError;
      if (err.status === -1) updateTransfer(t.id, { state: "canceled", bytesPerSec: 0 });
      else {
        updateTransfer(t.id, { state: "failed", bytesPerSec: 0, error: err.message });
        notify("error", `Upload of ${file.name} failed: ${err.message}`);
      }
    } finally {
      aborts.delete(t.id);
    }
  },
  /** Gets a short-lived download link from the device and hands it to the browser's download manager. */
  async download(fileId: string) {
    const e = entryById(fileId);
    if (e.kind !== "file") throw new Error("Only files can be downloaded");
    const { link, device } = ctx(e.folderId);
    if (!can(device, "files.read")) throw new Error("You don't have read access here");
    const { url } = await agent.ticket(link.agentUrl, link.token, e.folderId, joinPath(e.parentPath, e.name));
    const a = document.createElement("a");
    a.href = url;
    a.download = e.name;
    a.rel = "noopener";
    document.body.appendChild(a);
    a.click();
    a.remove();
    const t: Transfer = {
      id: uid("tr-"),
      direction: "download",
      deviceId: link.deviceId,
      folderId: e.folderId,
      parentPath: e.parentPath,
      fileName: e.name,
      fileId,
      size: e.size,
      transferred: e.size,
      bytesPerSec: 0,
      state: "done",
      path: device?.path ?? "lan",
      startedAt: Date.now(),
      finishedAt: Date.now(),
    };
    set((s) => ({ transfers: [t, ...s.transfers] }));
  },
  cancelTransfer(id: string) {
    const abort = aborts.get(id);
    if (abort) abort();
    else updateTransfer(id, { state: "canceled", bytesPerSec: 0 });
  },
  clearFinishedTransfers() {
    set((s) => ({ transfers: s.transfers.filter((t) => !["done", "canceled", "failed"].includes(t.state)) }));
  },

  // --- notices
  markNoticesRead() {
    set((s) => ({ notices: s.notices.map((n) => ({ ...n, read: true })) }));
  },
  clearNotices() {
    set(() => ({ notices: [] }));
  },
};

export { DEFAULT_AGENT_URL };
