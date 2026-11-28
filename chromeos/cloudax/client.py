"""HTTPS client for another CloudAx device (protocol v1) with the device key pinned.

The TLS handshake completes first; the peer certificate's key fingerprint is
compared with the pinned one BEFORE the request (and its bearer token) is sent.
"""

import hashlib
import http.client
import json
import os
import ssl
import urllib.parse

from .identity import fingerprint_of_cert


class AgentError(Exception):
    def __init__(self, message: str, status: int = 0):
        super().__init__(message)
        self.status = status


class Remote:
    def __init__(self, host: str, port: int, fingerprint: str = "", token: str = "", timeout: float = 15):
        self.host, self.port, self.pin, self.token, self.timeout = host, port, fingerprint, token, timeout
        self.seen = ""

    def _connect(self) -> http.client.HTTPSConnection:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE  # trust comes from the pinned key below, not from certificate authorities
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        conn = http.client.HTTPSConnection(self.host, self.port, context=ctx, timeout=self.timeout)
        try:
            conn.connect()
        except (OSError, ssl.SSLError):
            raise AgentError("Can't reach the device. Is CloudAx running on it, with network access on, and on the same Wi-Fi?")
        der = conn.sock.getpeercert(binary_form=True)
        self.seen = fingerprint_of_cert(der) if der else ""
        if self.pin and self.seen != self.pin:
            conn.close()
            raise AgentError("This device's key doesn't match the one you paired with. It may not be your device.")
        return conn

    def _headers(self, extra: dict | None = None) -> dict:
        h = {"User-Agent": "CloudAx-ChromeOS", "Connection": "close"}
        if self.token:
            h["Authorization"] = "Bearer " + self.token
        h.update(extra or {})
        return h

    @staticmethod
    def _check(resp, data: bytes):
        if 200 <= resp.status < 300:
            return
        try:
            msg = json.loads(data).get("error")
        except ValueError:
            msg = None
        raise AgentError(msg or f"Request failed ({resp.status})", resp.status)

    def call(self, method: str, path: str, body: dict | None = None):
        conn = self._connect()
        try:
            payload = json.dumps(body).encode() if body is not None else None
            hdr = self._headers({"Content-Type": "application/json"} if payload is not None else None)
            conn.request(method, path, body=payload, headers=hdr)
            resp = conn.getresponse()
            data = resp.read()
            self._check(resp, data)
            return json.loads(data) if data else None
        except (OSError, http.client.HTTPException) as e:
            raise AgentError(f"Connection lost ({e.__class__.__name__})")
        finally:
            conn.close()

    @staticmethod
    def q(s: str) -> str:
        return urllib.parse.quote(s, safe="")

    # ------------------------------------------------------------ API
    def info(self):
        return self.call("GET", "/api/v1/info")

    def pair(self, code: str, name: str, fingerprint: str):
        return self.call("POST", "/api/v1/pair", {"code": code, "name": name, "fingerprint": fingerprint, "platform": "chromeos"})

    def device(self):
        return self.call("GET", "/api/v1/device")

    def folders(self):
        return self.call("GET", "/api/v1/folders")

    def list(self, folder: str, path: str):
        return self.call("GET", f"/api/v1/fs/list?folder={self.q(folder)}&path={self.q(path)}")

    def mkdir(self, folder: str, path: str, name: str):
        return self.call("POST", "/api/v1/fs/mkdir", {"folder": folder, "path": path, "name": name})

    def rename(self, folder: str, path: str, name: str):
        return self.call("POST", "/api/v1/fs/rename", {"folder": folder, "path": path, "name": name})

    def delete(self, folder: str, path: str):
        return self.call("POST", "/api/v1/fs/delete", {"folder": folder, "path": path})

    def unpair(self):
        return self.call("POST", "/api/v1/unpair", {})

    def download(self, folder: str, path: str, dest: str, progress=lambda d, t: None, cancelled=lambda: False) -> None:
        url = self.call("POST", "/api/v1/fs/ticket", {"folder": folder, "path": path})["url"]
        ticket_path = url[url.index("/api/v1/"):]  # same device and connection rules as every other call
        conn = self._connect()
        part = dest + ".cloudax-part"
        try:
            conn.request("GET", ticket_path, headers=self._headers())
            resp = conn.getresponse()
            if resp.status != 200:
                self._check(resp, resp.read())
            total = int(resp.getheader("Content-Length") or 0)
            done = 0
            with open(part, "wb") as f:
                while True:
                    if cancelled():
                        raise AgentError("Canceled")
                    chunk = resp.read(256 * 1024)
                    if not chunk:
                        break
                    f.write(chunk)
                    done += len(chunk)
                    progress(done, total)
            if total and done != total:
                raise AgentError("Download interrupted")
            os.replace(part, dest)
        except (OSError, http.client.HTTPException) as e:
            raise AgentError(f"Download interrupted ({e.__class__.__name__})")
        finally:
            conn.close()
            if os.path.exists(part):
                os.remove(part)

    def upload(self, folder: str, parent: str, src: str, progress=lambda d, t: None, cancelled=lambda: False) -> str:
        size = os.path.getsize(src)
        h = hashlib.sha256()
        with open(src, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        name = os.path.basename(src)
        path = f"/api/v1/fs/upload?folder={self.q(folder)}&path={self.q(parent)}&name={self.q(name)}&sha256={h.hexdigest()}"
        conn = self._connect()
        try:
            conn.putrequest("PUT", path, skip_accept_encoding=True)
            for k, v in self._headers({"Content-Type": "application/octet-stream", "Content-Length": str(size)}).items():
                conn.putheader(k, v)
            conn.endheaders()
            done = 0
            with open(src, "rb") as f:
                while done < size:
                    if cancelled():
                        raise AgentError("Canceled")
                    chunk = f.read(256 * 1024)
                    if not chunk:
                        break
                    conn.send(chunk)
                    done += len(chunk)
                    progress(done, size)
            resp = conn.getresponse()
            data = resp.read()
            self._check(resp, data)
            return json.loads(data).get("sha256", "")
        except (OSError, http.client.HTTPException) as e:
            raise AgentError(f"Upload interrupted ({e.__class__.__name__})")
        finally:
            conn.close()
