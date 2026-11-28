/**
 * Client for the CloudAx local agent API (protocol v1), served by the
 * CloudAx native app on the same machine at http://127.0.0.1:47100.
 */
import type { Device, FileEntry, SharedFolder } from "./protocol";

export const DEFAULT_AGENT_URL = "http://127.0.0.1:47100";

export class AgentError extends Error {
  constructor(message: string, public status: number) {
    super(message);
  }
}

export interface AgentInfo {
  service: "cloudax-agent";
  protocol: number;
  id: string;
  name: string;
  platform: Device["platform"];
  appVersion: string;
  fingerprint: string;
}

type DeviceWire = Device & { uptimeMs?: number };

async function call<T>(base: string, path: string, opts: { token?: string; method?: string; body?: unknown; timeoutMs?: number } = {}): Promise<T> {
  let res: Response;
  try {
    res = await fetch(base + path, {
      method: opts.method ?? "GET",
      headers: {
        ...(opts.token ? { Authorization: `Bearer ${opts.token}` } : {}),
        ...(opts.body !== undefined ? { "Content-Type": "application/json" } : {}),
      },
      body: opts.body !== undefined ? JSON.stringify(opts.body) : undefined,
      cache: "no-store",
      signal: AbortSignal.timeout(opts.timeoutMs ?? 8000),
    });
  } catch {
    throw new AgentError("Can't reach CloudAx on this PC. Make sure the CloudAx app is running.", 0);
  }
  const text = await res.text();
  let data: unknown = null;
  try {
    data = text ? JSON.parse(text) : null;
  } catch {
    /* non-JSON */
  }
  if (!res.ok) throw new AgentError((data as { error?: string } | null)?.error ?? `Request failed (${res.status})`, res.status);
  return data as T;
}

export const agent = {
  info: (base: string) => call<AgentInfo>(base, "/api/v1/info", { timeoutMs: 4000 }),
  pair: (base: string, body: { code: string; name: string; fingerprint: string }) =>
    call<{ token: string; clientId: string; device: DeviceWire }>(base, "/api/v1/pair", { method: "POST", body }),
  device: (base: string, token: string) => call<DeviceWire>(base, "/api/v1/device", { token, timeoutMs: 4000 }),
  folders: (base: string, token: string) => call<SharedFolder[]>(base, "/api/v1/folders", { token }),
  list: (base: string, token: string, folder: string, path: string) =>
    call<FileEntry[]>(base, `/api/v1/fs/list?folder=${encodeURIComponent(folder)}&path=${encodeURIComponent(path)}`, { token }),
  ticket: (base: string, token: string, folder: string, path: string) =>
    call<{ url: string }>(base, "/api/v1/fs/ticket", { token, method: "POST", body: { folder, path } }),
  mkdir: (base: string, token: string, folder: string, path: string, name: string) =>
    call(base, "/api/v1/fs/mkdir", { token, method: "POST", body: { folder, path, name } }),
  rename: (base: string, token: string, folder: string, path: string, name: string) =>
    call(base, "/api/v1/fs/rename", { token, method: "POST", body: { folder, path, name } }),
  move: (base: string, token: string, folder: string, path: string, target: string) =>
    call(base, "/api/v1/fs/move", { token, method: "POST", body: { folder, path, target } }),
  remove: (base: string, token: string, folder: string, path: string) =>
    call(base, "/api/v1/fs/delete", { token, method: "POST", body: { folder, path } }),
  unpair: (base: string, token: string) => call(base, "/api/v1/unpair", { token, method: "POST", timeoutMs: 3000 }),

  /** Streams a file to the device. Resolves with the device-computed SHA-256. */
  upload(
    base: string,
    token: string,
    p: { folder: string; path: string; name: string; sha256?: string },
    file: File,
    onProgress: (sent: number) => void,
  ): { done: Promise<{ sha256: string; verified: boolean }>; abort: () => void } {
    const xhr = new XMLHttpRequest();
    const q = new URLSearchParams({ folder: p.folder, path: p.path, name: p.name, ...(p.sha256 ? { sha256: p.sha256 } : {}) });
    const done = new Promise<{ sha256: string; verified: boolean }>((resolve, reject) => {
      xhr.open("PUT", `${base}/api/v1/fs/upload?${q}`);
      xhr.setRequestHeader("Authorization", `Bearer ${token}`);
      xhr.setRequestHeader("Content-Type", "application/octet-stream");
      xhr.upload.onprogress = (e) => onProgress(e.loaded);
      xhr.onload = () => {
        let data: { error?: string; sha256?: string; verified?: boolean } = {};
        try {
          data = JSON.parse(xhr.responseText);
        } catch {
          /* ignore */
        }
        if (xhr.status >= 200 && xhr.status < 300) resolve({ sha256: data.sha256 ?? "", verified: !!data.verified });
        else reject(new AgentError(data.error ?? `Upload failed (${xhr.status})`, xhr.status));
      };
      xhr.onerror = () => reject(new AgentError("Connection to CloudAx was lost during upload", 0));
      xhr.onabort = () => reject(new AgentError("Canceled", -1));
      xhr.send(file);
    });
    return { done, abort: () => xhr.abort() };
  },
};
