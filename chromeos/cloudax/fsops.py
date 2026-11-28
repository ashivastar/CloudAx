"""File operations confined to one shared folder.

Client paths look like "/a/b" relative to the shared folder. Every component is
validated; ".." and symlinks are refused, and the final real path must stay
inside the folder. Deleted files go to the freedesktop Trash (~/.local/share/Trash).
"""

import datetime
import hashlib
import os
import shutil
import urllib.parse

PART = ".cloudax-part"


class FsError(Exception):
    def __init__(self, status: int, message: str):
        super().__init__(message)
        self.status = status


def valid_name(name: str) -> None:
    if not name or len(name.encode()) > 240:
        raise FsError(400, "Invalid name length")
    if name in (".", ".."):
        raise FsError(400, "Invalid name")
    if any(ord(c) < 0x20 for c in name) or "/" in name or "\\" in name:
        raise FsError(400, "Name contains characters that aren't allowed")


def resolve(root: str, rel: str) -> str:
    if not rel.startswith("/"):
        raise FsError(400, "Path must start with /")
    root = os.path.realpath(root)
    if not os.path.isdir(root):
        raise FsError(404, "Shared folder is missing on this device")
    path = root
    for comp in [c for c in rel.split("/") if c]:
        valid_name(comp)
        path = os.path.join(path, comp)
        if os.path.islink(path):
            raise FsError(403, "Links are not followed")
    real = os.path.realpath(path)
    if os.path.commonpath([real, root]) != root:
        raise FsError(403, "Outside the shared folder")
    return path


def join(parent: str, name: str) -> str:
    return "/" + name if parent in ("/", "") else parent.rstrip("/") + "/" + name


def list_dir(folder_id: str, root: str, rel: str) -> list:
    path = resolve(root, rel)
    if not os.path.isdir(path):
        raise FsError(404, "Folder not found")
    out = []
    try:
        with os.scandir(path) as it:
            for e in it:
                if e.name.startswith(".") or e.name.endswith(PART) or e.is_symlink():
                    continue
                try:
                    st = e.stat(follow_symlinks=False)
                except OSError:
                    continue
                is_dir = e.is_dir(follow_symlinks=False)
                out.append({"id": f"{folder_id}:{join(rel, e.name)}", "folderId": folder_id, "parentPath": rel, "name": e.name,
                            "kind": "dir" if is_dir else "file", "size": 0 if is_dir else st.st_size,
                            "modified": int(st.st_mtime * 1000)})
    except PermissionError:
        raise FsError(403, "This device denied access to that folder")
    return out


def mkdir(root: str, parent: str, name: str) -> None:
    valid_name(name)
    p = resolve(root, join(parent, name))
    try:
        os.mkdir(p)
    except FileExistsError:
        raise FsError(409, "Something with that name already exists")


def rename(root: str, rel: str, new_name: str) -> None:
    if rel in ("/", ""):
        raise FsError(400, "The shared folder itself can't be renamed")
    valid_name(new_name)
    src = resolve(root, rel)
    dst = resolve(root, join(rel.rsplit("/", 1)[0] or "/", new_name))
    if not os.path.lexists(src):
        raise FsError(404, "Not found")
    if os.path.lexists(dst):
        raise FsError(409, "Something with that name already exists")
    os.rename(src, dst)


def move(root: str, rel: str, target_dir: str) -> None:
    if rel in ("/", ""):
        raise FsError(400, "The shared folder itself can't be moved")
    name = rel.rsplit("/", 1)[-1]
    dest_rel = join(target_dir or "/", name)
    if dest_rel == rel:
        return
    if dest_rel.startswith(rel + "/"):
        raise FsError(400, "A folder can't be moved into itself")
    src, dst = resolve(root, rel), resolve(root, dest_rel)
    if os.path.lexists(dst):
        raise FsError(409, "The destination already has an item with that name")
    os.rename(src, dst)


def trash(root: str, rel: str) -> None:
    """Moves to the freedesktop Trash so it can be restored from the Files app."""
    if rel in ("/", ""):
        raise FsError(400, "The shared folder itself can't be deleted")
    src = resolve(root, rel)
    if not os.path.lexists(src):
        raise FsError(404, "Not found")
    base = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    files, info = os.path.join(base, "Trash", "files"), os.path.join(base, "Trash", "info")
    os.makedirs(files, exist_ok=True)
    os.makedirs(info, exist_ok=True)
    name = os.path.basename(src)
    stem, ext = os.path.splitext(name)
    candidate, i = name, 1
    while os.path.lexists(os.path.join(files, candidate)) or os.path.exists(os.path.join(info, candidate + ".trashinfo")):
        candidate, i = f"{stem}.{i}{ext}", i + 1
    with open(os.path.join(info, candidate + ".trashinfo"), "w", encoding="utf-8") as f:
        f.write("[Trash Info]\nPath=%s\nDeletionDate=%s\n" % (urllib.parse.quote(os.path.abspath(src)),
                                                            datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")))
    shutil.move(src, os.path.join(files, candidate))


def receive(root: str, parent: str, name: str, length: int, sha256: str, reader, overwrite: bool = False) -> str:
    """Streams `length` bytes from reader.read() into the folder; verifies SHA-256. Returns the digest."""
    valid_name(name)
    folder = resolve(root, parent)
    dest = resolve(root, join(parent, name))
    if not os.path.isdir(folder):
        raise FsError(404, "Folder not found")
    if os.path.lexists(dest) and not overwrite:
        raise FsError(409, "A file with that name already exists")
    if shutil.disk_usage(folder).free < length + (64 << 20):
        raise FsError(507, "Not enough free space on this device")
    part = dest + PART
    h = hashlib.sha256()
    got = 0
    try:
        with open(part, "wb") as f:
            while got < length:
                chunk = reader.read(min(256 * 1024, length - got))
                if not chunk:
                    break
                h.update(chunk)
                f.write(chunk)
                got += len(chunk)
        if got != length:
            raise FsError(400, "Upload interrupted")
        digest = h.hexdigest()
        if sha256 and sha256.lower() != digest:
            raise FsError(422, "Integrity check failed: SHA-256 does not match")
        os.replace(part, dest)
        return digest
    except BaseException:
        try:
            os.remove(part)
        except OSError:
            pass
        raise
