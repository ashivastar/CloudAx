"use client";

/**
 * Folders THIS browser shares with the other devices.
 *
 * A browser can't accept connections, so sharing works through a paired
 * CloudAx PC (protocol §7 "Browser shares"): the tab tells the PC which
 * folders it shares (PUT /relay/shares), then keeps asking it for work
 * (GET /relay/next, a 25 s long-poll). When a phone or the PC opens one of
 * those folders, the PC hands the request to this tab, which performs it on
 * the real folder with the File System Access API and answers.
 *
 * Folder handles are kept in IndexedDB; Chrome asks again for permission
 * after a restart, so the user resumes sharing with one click.
 * Sharing stops when the tab is closed.
 */

import { useSyncExternalStore } from "react";
import { getState, type Link } from "./store";
import { uid, validName } from "./format";

// ---------------------------------------------------------------- types

/** Loose typing: the File System Access API is not fully in lib.dom yet. */
type DirHandle = FileSystemDirectoryHandle & {
  values(): AsyncIterable<FileSystemDirectoryHandle | FileSystemFileHandle>;
  queryPermission(d: { mode: "read" | "readwrite" }): Promise<PermissionState>;
  requestPermission(d: { mode: "read" | "readwrite" }): Promise<PermissionState>;
};
type AnyHandle = (FileSystemDirectoryHandle | FileSystemFileHandle) & {
  move?: (a: unknown, b?: unknown) => Promise<void>;
};

export interface LocalShare {
  id: string;
  name: string;
  readOnly: boolean;
  handle: DirHandle;
  addedAt: number;
}

export interface ShareView {
  id: string;
  name: string;
  readOnly: boolean;
  /** "granted" = being shared; otherwise the user must click Resume. */
  permission: PermissionState;
}

export type HubState = "connecting" | "online" | "offline" | "unsupported";

export interface ShareActivity {
  id: string;
  time: number;
  text: string;
  ok: boolean;
}

interface SharesState {
  loaded: boolean;
  supported: boolean;
  shares: ShareView[];
  /** Per paired device: is it carrying our shares? */
  hubs: Record<string, { state: HubState; error?: string }>;
  activity: ShareActivity[];
}

let st: SharesState = { loaded: false, supported: false, shares: [], hubs: {}, activity: [] };
const listeners = new Set<() => void>();
const handles = new Map<string, LocalShare>();

function set(patch: Partial<SharesState>) {
  st = { ...st, ...patch };
  listeners.forEach((l) => l());
}

export function useShares<T>(select: (s: SharesState) => T): T {
  return useSyncExternalStore(
    (l) => {
      listeners.add(l);
      start();
      return () => listeners.delete(l);
    },
    () => select(st),
    () => select({ loaded: false, supported: false, shares: [], hubs: {}, activity: [] }),
  );
}

// ---------------------------------------------------------------- IndexedDB

const DB = "cloudax-shares";

function db(): Promise<IDBDatabase> {
  return new Promise((resolve, reject) => {
    const r = indexedDB.open(DB, 1);
    r.onupgradeneeded = () => r.result.createObjectStore("shares", { keyPath: "id" });
    r.onsuccess = () => resolve(r.result);
    r.onerror = () => reject(r.error);
  });
}

async function tx<T>(mode: IDBTransactionMode, fn: (s: IDBObjectStore) => IDBRequest<T>): Promise<T> {
  const d = await db();
  return new Promise((resolve, reject) => {
    const req = fn(d.transaction("shares", mode).objectStore("shares"));
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}

// ---------------------------------------------------------------- shares

const mode = (s: LocalShare) => (s.readOnly ? "read" : "readwrite");

async function refreshViews() {
  const views: ShareView[] = [];
  for (const s of [...handles.values()].sort((a, b) => a.addedAt - b.addedAt)) {
    let permission: PermissionState = "prompt";
    try {
      permission = await s.handle.queryPermission({ mode: mode(s) });
    } catch {
      /* ignore */
    }
    views.push({ id: s.id, name: s.name, readOnly: s.readOnly, permission });
  }
  set({ shares: views });
  wake();
}

let started = false;

function start() {
  if (started || typeof window === "undefined") return;
  started = true;
  const supported = "showDirectoryPicker" in window && typeof indexedDB !== "undefined";
  set({ supported });
  if (!supported) return set({ loaded: true });
  void (async () => {
    try {
      const all = await tx<LocalShare[]>("readonly", (s) => s.getAll() as IDBRequest<LocalShare[]>);
      for (const s of all) handles.set(s.id, s);
    } catch {
      /* no storage: start empty */
    }
    await refreshViews();
    set({ loaded: true });
    setInterval(syncLoops, 3000);
    syncLoops();
  })();
}

function log(text: string, ok = true) {
  set({ activity: [{ id: uid("a-"), time: Date.now(), text, ok }, ...st.activity].slice(0, 30) });
}

export const shareActions = {
  /** Must run from a click: opens Chrome's folder picker. */
  async add() {
    const pick = (window as unknown as { showDirectoryPicker: (o: object) => Promise<DirHandle> }).showDirectoryPicker;
    let handle: DirHandle;
    try {
      handle = await pick({ id: "cloudax-share", mode: "readwrite" });
    } catch (e) {
      if ((e as DOMException).name === "AbortError") return null;
      throw e;
    }
    for (const s of handles.values())
      if (await s.handle.isSameEntry(handle)) throw new Error(`"${handle.name}" is already shared`);
    const s: LocalShare = { id: uid("s").replace(/[^a-z0-9-]/gi, ""), name: handle.name, readOnly: false, handle, addedAt: Date.now() };
    await tx("readwrite", (o) => o.put(s));
    handles.set(s.id, s);
    await refreshViews();
    return s.name;
  },
  async remove(id: string) {
    handles.delete(id);
    await tx("readwrite", (o) => o.delete(id));
    await refreshViews();
  },
  async setReadOnly(id: string, readOnly: boolean) {
    const s = handles.get(id);
    if (!s) return;
    if (!readOnly && (await s.handle.requestPermission({ mode: "readwrite" })) !== "granted") throw new Error("Chrome didn't allow changes to this folder");
    s.readOnly = readOnly;
    await tx("readwrite", (o) => o.put(s));
    await refreshViews();
  },
  /** Must run from a click: Chrome asks again after a restart. */
  async resume(id?: string) {
    for (const s of handles.values()) {
      if (id && s.id !== id) continue;
      try {
        await s.handle.requestPermission({ mode: mode(s) });
      } catch {
        /* the user can try again */
      }
    }
    await refreshViews();
  },
};

// ---------------------------------------------------------------- hub loops

/** CloudAx for Windows and Android carry browser shares (relay). */
const isHub = (l: Link) => l.lastDevice?.platform === "windows" || l.lastDevice?.platform === "android";
const loops = new Map<string, { stop: boolean }>();
let wakers: (() => void)[] = [];

function wake() {
  const w = wakers;
  wakers = [];
  w.forEach((f) => f());
}

const sleep = (ms: number) =>
  new Promise<void>((r) => {
    const t = setTimeout(r, ms);
    wakers.push(() => {
      clearTimeout(t);
      r();
    });
  });

function setHub(deviceId: string, state: HubState, error?: string) {
  const cur = st.hubs[deviceId];
  if (cur?.state === state && cur?.error === error) return;
  set({ hubs: { ...st.hubs, [deviceId]: { state, error } } });
}

function syncLoops() {
  const links = getState().links.filter(isHub);
  for (const l of links) if (!loops.has(l.deviceId)) {
    const flag = { stop: false };
    loops.set(l.deviceId, flag);
    void loop(l.deviceId, flag);
  }
  for (const [id, flag] of loops)
    if (!links.some((l) => l.deviceId === id)) {
      flag.stop = true;
      loops.delete(id);
      const hubs = { ...st.hubs };
      delete hubs[id];
      set({ hubs });
    }
}

function granted() {
  return st.shares.filter((s) => s.permission === "granted");
}

async function loop(deviceId: string, flag: { stop: boolean }) {
  let lastSent = "";
  while (!flag.stop) {
    const link = getState().links.find((l) => l.deviceId === deviceId);
    if (!link) return;
    const auth = { Authorization: `Bearer ${link.token}` };
    const folders = granted().map((s) => ({ id: s.id, name: s.name, readOnly: s.readOnly }));
    try {
      // Always restate what we share: the PC forgets it when it restarts.
      const sent = JSON.stringify({ folders });
      const r = await fetch(`${link.agentUrl}/api/v1/relay/shares`, {
        method: "PUT",
        headers: { ...auth, "Content-Type": "application/json" },
        body: sent,
        cache: "no-store",
        signal: AbortSignal.timeout(8000),
      });
      if (r.status === 404 || r.status === 405) {
        setHub(deviceId, "unsupported", "Update CloudAx on this device to share folders from a browser.");
        await sleep(60000);
        continue;
      }
      if (!r.ok) throw new Error(r.status === 401 ? "This device removed this browser. Pair again." : `The device answered ${r.status}`);
      if (sent !== lastSent && folders.length) log(`Sharing ${folders.length} folder(s) through ${link.lastDevice.name}`);
      lastSent = sent;
      setHub(deviceId, "online");
      if (!folders.length) {
        await sleep(15000);
        continue;
      }
      const n = await fetch(`${link.agentUrl}/api/v1/relay/next`, { headers: auth, cache: "no-store", signal: AbortSignal.timeout(35000) });
      setHub(deviceId, "online");
      if (n.status === 200) void runJob(link, await n.json());
      else if (n.status !== 204) await sleep(3000);
    } catch (e) {
      const msg = (e as Error).name === "TimeoutError" ? "The device didn't answer" : (e as Error).message === "Failed to fetch" ? "Can't reach this device (is CloudAx open on it?)" : (e as Error).message;
      setHub(deviceId, "offline", msg);
      await sleep(5000);
    }
  }
}

// ---------------------------------------------------------------- jobs

interface Job {
  id: string;
  op: "list" | "read" | "write" | "mkdir" | "rename" | "move" | "delete";
  folder: string;
  path: string;
  name?: string;
  target?: string;
  size?: number;
}

class JobError extends Error {
  constructor(public status: number, message: string) {
    super(message);
  }
}

function segments(path: string): string[] {
  const parts = (path || "/").split("/").filter(Boolean);
  for (const p of parts) if (p === "." || p === ".." || p.includes("\\")) throw new JobError(400, "Invalid path");
  return parts;
}

async function dirAt(root: DirHandle, parts: string[]): Promise<DirHandle> {
  let d = root;
  for (const p of parts) d = (await d.getDirectoryHandle(p)) as DirHandle;
  return d;
}

/** Parent directory + entry name for a path inside the share. */
async function entryAt(root: DirHandle, path: string) {
  const parts = segments(path);
  if (!parts.length) throw new JobError(400, "The shared folder itself can't be changed");
  const name = parts.pop()!;
  const parent = await dirAt(root, parts);
  let handle: AnyHandle;
  try {
    handle = await parent.getFileHandle(name);
  } catch (e) {
    if ((e as DOMException).name !== "TypeMismatchError") throw e;
    handle = await parent.getDirectoryHandle(name);
  }
  return { parent, name, handle };
}

async function exists(dir: DirHandle, name: string) {
  for (const get of [() => dir.getFileHandle(name), () => dir.getDirectoryHandle(name)])
    try {
      await get();
      return true;
    } catch (e) {
      if ((e as DOMException).name === "TypeMismatchError") return true;
    }
  return false;
}

function statusOf(e: unknown): [number, string] {
  if (e instanceof JobError) return [e.status, e.message];
  const d = e as DOMException;
  switch (d?.name) {
    case "NotFoundError":
      return [404, "Not found"];
    case "NotAllowedError":
    case "SecurityError":
      return [403, "Chrome doesn't allow access to this folder right now. Open CloudAx in that browser and resume sharing."];
    case "TypeMismatchError":
    case "InvalidModificationError":
      return [409, "Something with that name is already there"];
    case "NoModificationAllowedError":
      return [423, "The file is in use"];
    case "QuotaExceededError":
      return [507, "Not enough space"];
    default:
      return [500, d?.message || "Failed on the sharing browser"];
  }
}

async function runJob(link: Link, job: Job) {
  const base = link.agentUrl;
  const auth = { Authorization: `Bearer ${link.token}` };
  const done = (body: object) =>
    fetch(`${base}/api/v1/relay/done`, {
      method: "POST",
      headers: { ...auth, "Content-Type": "application/json" },
      body: JSON.stringify({ id: job.id, ...body }),
      cache: "no-store",
    }).catch(() => undefined);
  const who = link.lastDevice.name;
  try {
    const share = handles.get(job.folder);
    if (!share) throw new JobError(404, "This browser no longer shares that folder");
    const root = share.handle;
    const writes = !["list", "read"].includes(job.op);
    if (writes && share.readOnly) throw new JobError(403, "This folder is shared read-only");
    let result: unknown = null;
    switch (job.op) {
      case "list": {
        const dir = await dirAt(root, segments(job.path));
        const out: { name: string; kind: string; size: number; modified: number }[] = [];
        for await (const h of dir.values()) {
          if (h.kind === "file") {
            const f = await (h as FileSystemFileHandle).getFile();
            out.push({ name: h.name, kind: "file", size: f.size, modified: f.lastModified });
          } else out.push({ name: h.name, kind: "dir", size: 0, modified: 0 });
        }
        result = out;
        break;
      }
      case "read": {
        const { handle, name } = await entryAt(root, job.path);
        if (handle.kind !== "file") throw new JobError(400, "Only files can be downloaded");
        const file = await (handle as FileSystemFileHandle).getFile();
        const r = await fetch(`${base}/api/v1/relay/data?id=${encodeURIComponent(job.id)}`, {
          method: "PUT",
          headers: { ...auth, "Content-Type": "application/octet-stream" },
          body: file,
        });
        if (!r.ok) throw new JobError(502, "Couldn't send the file");
        log(`${who} downloaded ${name}`);
        break;
      }
      case "write": {
        const name = job.name ?? "";
        if (validName(name)) throw new JobError(400, validName(name)!);
        const dir = await dirAt(root, segments(job.path));
        if (await exists(dir, name)) throw new JobError(409, `${name} already exists here`);
        const r = await fetch(`${base}/api/v1/relay/data?id=${encodeURIComponent(job.id)}`, { headers: auth, cache: "no-store" });
        if (!r.ok || !r.body) throw new JobError(502, "Couldn't get the file");
        const fh = await dir.getFileHandle(name, { create: true });
        const w = await fh.createWritable();
        await r.body.pipeTo(w as unknown as WritableStream<Uint8Array>);
        log(`${who} saved ${name} here`);
        break;
      }
      case "mkdir": {
        const name = job.name ?? "";
        if (validName(name)) throw new JobError(400, validName(name)!);
        const dir = await dirAt(root, segments(job.path));
        if (await exists(dir, name)) throw new JobError(409, "Something with that name is already there");
        await dir.getDirectoryHandle(name, { create: true });
        log(`${who} made the folder ${name}`);
        break;
      }
      case "rename": {
        const name = job.name ?? "";
        if (validName(name)) throw new JobError(400, validName(name)!);
        const { handle, name: old } = await entryAt(root, job.path);
        if (!handle.move) throw new JobError(501, "This browser can't rename files yet");
        await handle.move(name);
        log(`${who} renamed ${old} to ${name}`);
        break;
      }
      case "move": {
        const { handle, name } = await entryAt(root, job.path);
        if (!handle.move) throw new JobError(501, "This browser can't move files yet");
        await handle.move(await dirAt(root, segments(job.target ?? "/")));
        log(`${who} moved ${name}`);
        break;
      }
      case "delete": {
        const { parent, name } = await entryAt(root, job.path);
        await parent.removeEntry(name, { recursive: true });
        log(`${who} deleted ${name}`, true);
        break;
      }
      default:
        throw new JobError(400, "Unknown request");
    }
    await done({ ok: true, result });
  } catch (e) {
    const [status, error] = statusOf(e);
    if (job.op !== "list" || status !== 404) log(`${who}: ${job.op} ${job.name ?? job.path} failed — ${error}`, false);
    await done({ ok: false, status, error });
  }
}

