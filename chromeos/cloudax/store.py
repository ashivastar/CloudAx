"""Persistent settings: shared folders, paired clients (who may open this device),
and remotes (devices this device can open). Thread-safe."""

import base64
import hashlib
import hmac
import json
import os
import secrets
import socket
import threading
import time

PERMS = ("files.read", "files.write", "files.delete", "diagnostics")


def config_dir() -> str:
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    d = os.path.join(base, "cloudax")
    os.makedirs(d, mode=0o700, exist_ok=True)
    return d


def sha256_hex(s: str) -> str:
    return hashlib.sha256(s.encode()).hexdigest()


def default_name() -> str:
    host = socket.gethostname()
    return "Chromebox" if host in ("penguin", "localhost", "") else host


class Store:
    def __init__(self, path: str | None = None):
        self.path = path or os.path.join(config_dir(), "config.json")
        self.lock = threading.RLock()
        self.code: dict | None = None  # {"code", "expires", "attempts"}; memory only
        self.data = {"deviceName": default_name(), "port": 47102, "sharing": False,
                     "dirs": [], "clients": [], "remotes": []}
        if os.path.exists(self.path):
            try:
                with open(self.path, encoding="utf-8") as f:
                    self.data.update(json.load(f))
            except (OSError, ValueError):
                pass
        self.listeners: list = []

    # ------------------------------------------------------------ basics
    def save(self) -> None:
        with self.lock:
            tmp = self.path + ".tmp"
            fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)  # tokens inside: owner only
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                json.dump(self.data, f, indent=1)
            os.replace(tmp, self.path)
        self.changed()

    def changed(self) -> None:
        for fn in list(self.listeners):
            try:
                fn()
            except Exception:
                pass

    def get(self, key):
        with self.lock:
            return json.loads(json.dumps(self.data[key]))  # deep copy

    def set(self, key, value) -> None:
        with self.lock:
            self.data[key] = value
            self.save()

    # ------------------------------------------------------------ shared folders
    def add_dir(self, path: str) -> dict:
        path = os.path.realpath(path)
        with self.lock:
            for d in self.data["dirs"]:
                if d["path"] == path:
                    return d
            d = {"id": "f-" + secrets.token_hex(4), "name": os.path.basename(path) or path, "path": path, "readOnly": False}
            self.data["dirs"].append(d)
            self.save()
            return d

    def update_dir(self, dir_id: str, **kw) -> None:
        with self.lock:
            for d in self.data["dirs"]:
                if d["id"] == dir_id:
                    d.update(kw)
            self.save()

    def remove_dir(self, dir_id: str) -> None:
        with self.lock:
            self.data["dirs"] = [d for d in self.data["dirs"] if d["id"] != dir_id]
            self.save()

    def find_dir(self, dir_id: str) -> dict | None:
        with self.lock:
            return next((dict(d) for d in self.data["dirs"] if d["id"] == dir_id), None)

    # ------------------------------------------------------------ pairing (others pair with this device)
    def new_code(self) -> str:
        alpha = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
        with self.lock:
            self.code = {"code": "".join(secrets.choice(alpha) for _ in range(8)), "expires": time.time() + 300, "attempts": 0}
        self.changed()
        return self.code["code"]

    def cancel_code(self) -> None:
        with self.lock:
            self.code = None
        self.changed()

    def complete_pairing(self, code_in: str, name: str, fingerprint: str, platform: str):
        """Returns (client, token) or raises ValueError with a user-facing message."""
        code = "".join(c for c in code_in.upper() if c.isalnum())
        with self.lock:
            c = self.code
            if not c or time.time() > c["expires"]:
                self.code = None
                raise ValueError("No active pairing code. Create one in CloudAx on the Chromebox (Share tab).")
            if not hmac.compare_digest(code.encode(), c["code"].encode()):
                c["attempts"] += 1
                if c["attempts"] >= 5:
                    self.code = None
                    raise ValueError("Too many wrong attempts. Create a new code on the Chromebox.")
                raise ValueError("Wrong pairing code.")
            self.code = None
            token = base64.urlsafe_b64encode(secrets.token_bytes(32)).rstrip(b"=").decode()
            now = int(time.time() * 1000)
            client = {"id": "cli-" + secrets.token_hex(6), "name": (name or "Device")[:80],
                      "platform": platform if platform in ("windows", "android", "chromeos") else "web",
                      "fingerprint": fingerprint[:64], "tokenHash": sha256_hex(token),
                      "permissions": ["files.read", "diagnostics"],  # read-only until allowed here
                      "pairedAt": now, "lastSeen": now}
            self.data["clients"].append(client)
            self.save()
            return dict(client), token

    def client_for_token(self, token: str) -> dict | None:
        h = sha256_hex(token)
        with self.lock:
            for c in self.data["clients"]:
                if hmac.compare_digest(c["tokenHash"], h):
                    c["lastSeen"] = int(time.time() * 1000)
                    return dict(c)
        return None

    def set_permission(self, client_id: str, perm: str, on: bool) -> None:
        with self.lock:
            for c in self.data["clients"]:
                if c["id"] == client_id:
                    p = set(c["permissions"])
                    p.add(perm) if on else p.discard(perm)
                    c["permissions"] = sorted(p)
            self.save()

    def remove_client(self, client_id: str) -> None:
        with self.lock:
            self.data["clients"] = [c for c in self.data["clients"] if c["id"] != client_id]
            self.save()

    # ------------------------------------------------------------ remotes (devices this one can open)
    def put_remote(self, remote: dict) -> None:
        with self.lock:
            self.data["remotes"] = [r for r in self.data["remotes"] if r["deviceId"] != remote["deviceId"]] + [remote]
            self.save()

    def remove_remote(self, device_id: str) -> None:
        with self.lock:
            self.data["remotes"] = [r for r in self.data["remotes"] if r["deviceId"] != device_id]
            self.save()
