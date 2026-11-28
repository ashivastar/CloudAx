/**
 * CloudAx shared protocol types (web side).
 *
 * These mirror the message/record shapes described in /protocol/PROTOCOL.md.
 * The native apps (Rust core) and the coordination server must use the same
 * field names so every client stays wire-compatible.
 */

export const PROTOCOL_VERSION = 1;

export type Platform = "windows" | "android" | "chromeos" | "web";

export type Presence = "online" | "idle" | "offline";

/** How bytes actually travel between this browser and the device. */
export type ConnectionPath =
  | "lan" // same network, direct
  | "direct-ipv6" // direct over global IPv6
  | "direct-ipv4" // direct over public IPv4 / port-forward
  | "hole-punched" // direct after UDP hole punching
  | "relay" // via relay.axaption.com (end-to-end encrypted)
  | "none";

export type Permission =
  | "files.read"
  | "files.write"
  | "files.delete"
  | "sync.view"
  | "diagnostics"
  | "pairing" // pair devices for the PC (Chromebox: receive / send pairing requests through it)
  | "remote.exec"; // disabled by default, needs extra confirmation

export interface Device {
  id: string;
  name: string;
  platform: Platform;
  os: string;
  appVersion: string;
  presence: Presence;
  path: ConnectionPath;
  /** 0–100, derived from latency, loss and path. */
  quality: number;
  latencyMs: number | null;
  localIp: string | null;
  publicEndpoint: string | null;
  lastSeen: number;
  /** A paired device must be explicitly authorized before it gets any access. */
  authorized: boolean;
  /** SHA-256 of the device's public key, shown for out-of-band verification. */
  fingerprint: string;
  /** What THIS web session may do on that device. */
  permissions: Permission[];
  pairedAt: number;
}

export interface SharedFolder {
  id: string;
  deviceId: string;
  name: string;
  /** Path on the device (display only — never a full-filesystem root by default). */
  path: string;
  webAccess: boolean;
  readOnly: boolean;
}

export interface FileEntry {
  id: string;
  folderId: string;
  /** "/" for the folder root, "/Sub/Dir" otherwise. */
  parentPath: string;
  name: string;
  kind: "file" | "dir";
  size: number;
  modified: number;
  sha256?: string;
}

export type TransferState = "queued" | "hashing" | "active" | "paused" | "done" | "failed" | "canceled";

export interface Transfer {
  id: string;
  direction: "upload" | "download";
  deviceId: string;
  folderId: string;
  parentPath: string;
  fileName: string;
  fileId?: string;
  size: number;
  transferred: number;
  bytesPerSec: number;
  state: TransferState;
  path: ConnectionPath;
  startedAt: number;
  finishedAt?: number;
  sha256?: string;
  error?: string;
}

export type SyncState = "idle" | "syncing" | "conflict" | "error" | "paused";

export interface SyncJob {
  id: string;
  name: string;
  deviceIds: string[];
  folderPath: string;
  state: SyncState;
  lastSync: number | null;
  pendingFiles: number;
  conflicts: number;
  totalFiles: number;
}

export interface Notice {
  id: string;
  time: number;
  level: "info" | "warn" | "error";
  text: string;
  read: boolean;
}

export interface Session {
  user: { name: string; email: string };
  webDeviceId: string;
  issuedAt: number;
  expiresAt: number;
}

export const ALL_PERMISSIONS: { key: Permission; label: string; hint: string; dangerous?: boolean }[] = [
  { key: "files.read", label: "Browse & download", hint: "List shared folders and download files" },
  { key: "files.write", label: "Upload & edit", hint: "Upload, create folders, rename" },
  { key: "files.delete", label: "Delete", hint: "Delete files and folders in shared folders" },
  { key: "sync.view", label: "Sync status", hint: "View folder synchronization status" },
  { key: "diagnostics", label: "Diagnostics", hint: "Read connection and health diagnostics" },
  { key: "pairing", label: "Manage pairing", hint: "Receive and send pairing requests for the PC (Pair a device page)" },
  {
    key: "remote.exec",
    label: "Remote commands",
    hint: "Run commands on the device. Off by default; also needs approval on the device itself.",
    dangerous: true,
  },
];
