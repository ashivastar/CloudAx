"use client";

import Link from "next/link";
import { Suspense, useEffect, useMemo, useRef, useState } from "react";
import { useRouter, useSearchParams } from "next/navigation";
import { actions, can, dirKey, useStore, WEB_UPLOAD_LIMIT } from "@/lib/store";
import type { FileEntry } from "@/lib/protocol";
import { ago, bytes, joinPath } from "@/lib/format";
import { Icon } from "@/components/Icon";
import { Callout, Empty, PageHeader, useAction } from "@/components/ui";

export default function FilesPage() {
  return (
    <Suspense fallback={null}>
      <Files />
    </Suspense>
  );
}

function Files() {
  const router = useRouter();
  const params = useSearchParams();
  const run = useAction();
  const devices = useStore((s) => s.devices);
  const folders = useStore((s) => s.folders);
  const files = useStore((s) => s.files);
  const dirs = useStore((s) => s.dirs);

  const usable = useMemo(() => devices.filter((d) => d.authorized), [devices]);
  const deviceId = params.get("device") ?? usable[0]?.id ?? "";
  const device = devices.find((d) => d.id === deviceId);
  const webFolders = useMemo(() => folders.filter((f) => f.deviceId === deviceId), [folders, deviceId]);
  const folderId = params.get("folder") ?? webFolders[0]?.id ?? "";
  const folder = webFolders.find((f) => f.id === folderId);
  const path = params.get("path") ?? "/";
  const status = dirs[dirKey(folderId, path)];

  const [over, setOver] = useState(false);
  const inputRef = useRef<HTMLInputElement>(null);

  const go = (next: { device?: string; folder?: string; path?: string }) => {
    const q = new URLSearchParams();
    q.set("device", next.device ?? deviceId);
    const f = next.folder ?? (next.device ? "" : folderId);
    if (f) q.set("folder", f);
    const p = next.path ?? (next.device || next.folder ? "/" : path);
    if (p !== "/") q.set("path", p);
    router.push(`/files?${q.toString()}`);
  };

  const online = device?.presence !== "offline";
  // Load the listing whenever the folder/path changes or the device comes back.
  useEffect(() => {
    if (folder && online && can(device, "files.read")) void actions.loadDir(folder.id, path);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [folder?.id, path, online]);

  const entries = useMemo(
    () =>
      files
        .filter((f) => f.folderId === folderId && f.parentPath === path)
        .sort((a, b) => (a.kind === b.kind ? a.name.localeCompare(b.name) : a.kind === "dir" ? -1 : 1)),
    [files, folderId, path],
  );

  const canRead = can(device, "files.read") && online;
  const canWrite = !!folder && !folder.readOnly && can(device, "files.write") && online;
  const canDelete = !!folder && !folder.readOnly && can(device, "files.delete") && online;

  function uploadFiles(list: FileList | File[] | null) {
    if (!list || !folder) return;
    const arr = Array.from(list);
    arr.forEach((file) => run(() => actions.upload(folder.id, path, file)));
    if (arr.length) run(() => {}, `${arr.length} file${arr.length > 1 ? "s" : ""} uploading — see Transfers`);
  }

  function newFolder() {
    const name = prompt("New folder name");
    if (name) run(() => actions.createFolder(folderId, path, name), "Folder created");
  }

  function rename(e: FileEntry) {
    const name = prompt("Rename to", e.name);
    if (name && name !== e.name) run(() => actions.renameEntry(e.id, name), "Renamed");
  }

  function move(e: FileEntry) {
    const dirsHere = files.filter((f) => f.folderId === folderId && f.kind === "dir" && f.id !== e.id).map((f) => joinPath(f.parentPath, f.name));
    const known = Array.from(new Set(["/", ...dirsHere])).sort();
    const dest = prompt(`Move "${e.name}" to which folder? (path inside ${folder?.name})\n\nFolders opened so far:\n${known.join("\n")}`, path);
    if (dest == null) return;
    const clean = ("/" + dest.trim().replace(/^\/+|\/+$/g, "")).replace(/\/+/g, "/");
    if (clean !== e.parentPath) run(() => actions.moveEntry(e.id, clean), `Moved to ${clean}`);
  }

  function remove(e: FileEntry) {
    if (confirm(`Delete "${e.name}"${e.kind === "dir" ? " and everything inside it" : ""} on ${device?.name}?\n\nIt goes to that PC's Recycle Bin.`))
      run(() => actions.deleteEntry(e.id), "Moved to Recycle Bin");
  }

  if (usable.length === 0) {
    return (
      <>
        <PageHeader title="Files" />
        <div className="card">
          <Empty icon="folder" title="No paired devices">
            <p>Pair this browser with CloudAx on your PC to browse its shared folders.</p>
            <Link href="/pair/#send" className="btn primary">Pair a device</Link>
          </Empty>
        </div>
      </>
    );
  }

  const crumbs = path.split("/").filter(Boolean);

  return (
    <>
      <PageHeader title="Files" sub="Real files in the folders your devices share with this browser.">
        <button className="btn" onClick={() => folder && actions.loadDir(folder.id, path)} disabled={!folder || !canRead}>
          <Icon name="refresh" size={16} className={status?.loading ? "spin" : ""} /> Refresh
        </button>
        <button className="btn" onClick={newFolder} disabled={!canWrite}><Icon name="folderPlus" size={16} /> New folder</button>
        <button className="btn primary" onClick={() => inputRef.current?.click()} disabled={!canWrite}><Icon name="upload" size={16} /> Upload</button>
        <input ref={inputRef} type="file" multiple hidden onChange={(e) => { uploadFiles(e.target.files); e.target.value = ""; }} />
      </PageHeader>

      <div className="stack">
        {usable.length > 1 && (
          <div className="tabs" role="tablist" aria-label="Device">
            {usable.map((d) => (
              <button key={d.id} role="tab" aria-selected={d.id === deviceId} className={d.id === deviceId ? "on" : ""} onClick={() => go({ device: d.id })}>
                <span className={`dot ${d.presence}`} /> {d.name}
              </button>
            ))}
          </div>
        )}

        {!online && (
          <Callout tone="warn">
            <b>{device?.name} is offline.</b> Start the CloudAx app on it to reach its files.
          </Callout>
        )}
        {online && folder && !folder.readOnly && !can(device, "files.write") && (
          <Callout>
            This browser has <b>read-only</b> access. To upload, rename or delete, open CloudAx on {device?.name} → Connected apps and allow
            “Upload &amp; edit” / “Delete” for this browser.
          </Callout>
        )}

        {webFolders.length === 0 ? (
          <div className="card">
            <Empty icon="lock" title="No folders shared with the web">
              <p>Open CloudAx on {device?.name} → Shared folders → Add folder. It appears here within a few seconds.</p>
            </Empty>
          </div>
        ) : (
          <div
            className={`card dropzone ${over ? "over" : ""}`}
            onDragOver={(e) => { if (canWrite) { e.preventDefault(); setOver(true); } }}
            onDragLeave={() => setOver(false)}
            onDrop={(e) => { e.preventDefault(); setOver(false); if (canWrite) uploadFiles(e.dataTransfer.files); }}
          >
            <div className="row wrap" style={{ marginBottom: 14, justifyContent: "space-between" }}>
              <div className="tabs" role="tablist" aria-label="Shared folder">
                {webFolders.map((f) => (
                  <button key={f.id} role="tab" aria-selected={f.id === folderId} className={f.id === folderId ? "on" : ""} onClick={() => go({ folder: f.id })}>
                    <Icon name="folder" size={14} /> {f.name}
                  </button>
                ))}
              </div>
              {folder?.readOnly && <span className="badge"><Icon name="lock" size={12} /> Read-only</span>}
            </div>

            <nav className="crumbs" aria-label="Path" style={{ marginBottom: 8 }}>
              <button onClick={() => go({ path: "/" })}>{folder?.name}</button>
              {crumbs.map((c, i) => (
                <span key={i} className="row" style={{ gap: 4 }}>
                  <Icon name="chevron" size={12} className="faint" />
                  <button onClick={() => go({ path: "/" + crumbs.slice(0, i + 1).join("/") })}>{c}</button>
                </span>
              ))}
            </nav>

            {status?.error ? (
              <Callout tone="bad">{status.error}</Callout>
            ) : entries.length === 0 ? (
              status?.loading || !status ? (
                <div className="empty small"><Icon name="loader" size={16} className="spin" /> Loading…</div>
              ) : (
                <Empty icon="folder" title="This folder is empty">
                  {canWrite && <p className="small">Drag files here or use Upload (up to {bytes(WEB_UPLOAD_LIMIT)} each from the browser).</p>}
                </Empty>
              )
            ) : (
              <div className="table-wrap">
                <table className="table">
                  <thead>
                    <tr><th>Name</th><th className="hide-sm">Size</th><th className="hide-sm">Modified</th><th className="actions"><span className="sr-only">Actions</span></th></tr>
                  </thead>
                  <tbody>
                    {entries.map((e) => (
                      <tr key={e.id}>
                        <td>
                          {e.kind === "dir" ? (
                            <button className="file-name" onClick={() => go({ path: joinPath(path, e.name) })}>
                              <Icon name="folder" size={18} style={{ color: "var(--accent-2)" }} /> {e.name}
                            </button>
                          ) : (
                            <span className="file-name plain">
                              <Icon name="file" size={18} className="faint" /> <span className="ellipsis">{e.name}</span>
                            </span>
                          )}
                        </td>
                        <td className="muted hide-sm">{e.kind === "dir" ? "—" : bytes(e.size)}</td>
                        <td className="muted hide-sm">{ago(e.modified)}</td>
                        <td className="actions">
                          {e.kind === "file" && (
                            <button className="btn ghost icon sm" title="Download" aria-label={`Download ${e.name}`} disabled={!canRead}
                              onClick={() => run(() => actions.download(e.id), "Download started")}>
                              <Icon name="download" size={15} />
                            </button>
                          )}
                          <button className="btn ghost icon sm" title="Rename" aria-label={`Rename ${e.name}`} disabled={!canWrite} onClick={() => rename(e)}>
                            <Icon name="edit" size={15} />
                          </button>
                          <button className="btn ghost icon sm" title="Move" aria-label={`Move ${e.name}`} disabled={!canWrite} onClick={() => move(e)}>
                            <Icon name="move" size={15} />
                          </button>
                          <button className="btn ghost icon sm" title="Delete" aria-label={`Delete ${e.name}`} disabled={!canDelete} onClick={() => remove(e)}>
                            <Icon name="trash" size={15} />
                          </button>
                        </td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </div>
        )}
      </div>
    </>
  );
}
