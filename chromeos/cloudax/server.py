"""The device's side of protocol v1 (same routes as the Windows and Android agents,
see protocol/PROTOCOL.md §6) over HTTPS. The TLS certificate carries this device's
identity key, so paired devices pin the fingerprint shown in the app."""

import json
import os
import platform
import secrets
import socket
import ssl
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from . import VERSION, fsops
from .fsops import FsError


def local_ips() -> list:
    ips = set()
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("192.0.2.1", 9))  # no packet is sent; picks the outgoing interface
        ips.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    return sorted(ips)


def os_name() -> str:
    pretty = ""
    try:
        with open("/etc/os-release", encoding="utf-8") as f:
            for line in f:
                if line.startswith("PRETTY_NAME="):
                    pretty = line.split("=", 1)[1].strip().strip('"')
    except OSError:
        pass
    chromeos = os.path.exists("/opt/google/cros-containers")
    return ("ChromeOS · Linux " if chromeos else "Linux · ") + (pretty or platform.platform())


class Agent:
    """Owns the listening socket. start()/stop() may be called repeatedly."""

    def __init__(self, store, identity, log=lambda m: None):
        self.store, self.identity, self.log = store, identity, log
        self.httpd = None
        self.port = 0
        self.error = None
        self.tickets: dict = {}
        self.lock = threading.Lock()

    def start(self, port: int | None = None, bind: str = "0.0.0.0") -> bool:
        if self.httpd:
            return True
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        ctx.load_cert_chain(self.identity.cert_path, self.identity.key_path)
        agent = self
        base = port or self.store.get("port")
        for p in range(base, base + 9):
            try:
                httpd = _Server((bind, p), _Handler)
                break
            except OSError:
                httpd = None
        if not httpd:
            self.error = f"No free port between {base} and {base + 8}"
            return False
        httpd.socket = ctx.wrap_socket(httpd.socket, server_side=True, do_handshake_on_connect=False)
        httpd.agent = agent
        self.httpd, self.port, self.error = httpd, httpd.server_address[1], None
        threading.Thread(target=httpd.serve_forever, name="cloudax-agent", daemon=True).start()
        self.log(f"Sharing on port {self.port}")
        return True

    def stop(self) -> None:
        if self.httpd:
            self.httpd.shutdown()
            self.httpd.server_close()
            self.httpd, self.port = None, 0
            self.log("Sharing stopped")

    # ------------------------------------------------------------ helpers used by the handler
    def device_json(self, client: dict) -> dict:
        ips = local_ips()
        return {"id": self.identity.device_id, "name": self.store.get("deviceName"), "platform": "chromeos", "os": os_name(),
                "appVersion": VERSION, "presence": "online", "path": "lan", "quality": 100, "latencyMs": None,
                "localIp": ips[0] if ips else None, "publicEndpoint": None, "lastSeen": int(time.time() * 1000),
                "authorized": True, "fingerprint": self.identity.fingerprint, "permissions": client["permissions"],
                "pairedAt": client["pairedAt"]}

    def info_json(self) -> dict:
        return {"service": "cloudax-agent", "protocol": 1, "id": self.identity.device_id, "name": self.store.get("deviceName"),
                "platform": "chromeos", "appVersion": VERSION, "fingerprint": self.identity.fingerprint}


class _Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def handle_error(self, request, client_address):
        pass  # failed handshakes (scanners, wrong pins on the other side) are normal; don't spam stderr


class _Handler(BaseHTTPRequestHandler):
    server_version = "CloudAx"
    sys_version = ""
    protocol_version = "HTTP/1.1"

    def setup(self):
        self.request.settimeout(30)
        try:
            self.request.do_handshake()  # in this worker thread, never in the accept loop
        except (ssl.SSLError, OSError):
            self.request.close()
            raise
        super().setup()

    def log_message(self, fmt, *args):  # keep tokens out of any log
        pass

    # ------------------------------------------------------------ plumbing
    @property
    def agent(self) -> Agent:
        return self.server.agent

    def send_json(self, status: int, obj) -> None:
        body = json.dumps(obj).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)
        self.close_connection = True

    def body_json(self) -> dict:
        n = int(self.headers.get("Content-Length") or 0)
        if n > 64 * 1024:
            raise FsError(413, "Body too large")
        try:
            return json.loads(self.rfile.read(n) or b"{}")
        except ValueError:
            raise FsError(400, "Invalid JSON body")

    def do_GET(self):
        self.dispatch("GET")

    def do_POST(self):
        self.dispatch("POST")

    def do_PUT(self):
        self.dispatch("PUT")

    def dispatch(self, method: str) -> None:
        url = urllib.parse.urlsplit(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(url.query, keep_blank_values=True).items()}
        try:
            if self.headers.get("Origin"):
                raise FsError(403, "Browsers can't connect to this device directly")
            self.route(method, url.path, q)
        except FsError as e:
            self.send_json(e.status, {"error": str(e)})
        except (ConnectionError, ssl.SSLError, TimeoutError):
            self.close_connection = True
        except Exception:
            self.send_json(500, {"error": "Internal error"})

    # ------------------------------------------------------------ routes
    def route(self, method: str, path: str, q: dict) -> None:
        a, store = self.agent, self.agent.store
        if method == "GET" and path == "/api/v1/info":
            return self.send_json(200, a.info_json())
        if method == "POST" and path == "/api/v1/pair":
            b = self.body_json()
            try:
                client, token = store.complete_pairing(b.get("code", ""), b.get("name", ""), b.get("fingerprint", ""), b.get("platform", ""))
            except ValueError as e:
                raise FsError(403, str(e))
            a.log(f"Paired with {client['name']} (read-only)")
            return self.send_json(201, {"token": token, "clientId": client["id"], "device": a.device_json(client)})
        if method == "GET" and path == "/api/v1/fs/download":
            return self.download(q)

        auth = self.headers.get("Authorization", "")
        client = store.client_for_token(auth[7:].strip()) if auth.startswith("Bearer ") else None
        if not client:
            raise FsError(401, "Not paired or access revoked")

        if method == "GET" and path == "/api/v1/device":
            return self.send_json(200, a.device_json(client))
        if method == "GET" and path == "/api/v1/folders":
            return self.send_json(200, [{"id": d["id"], "deviceId": a.identity.device_id, "name": d["name"], "path": d["path"],
                                         "webAccess": True, "readOnly": d.get("readOnly", False)} for d in store.get("dirs")])
        if method == "GET" and path == "/api/v1/fs/list":
            self.need(client, "files.read")
            d = self.folder(q.get("folder", ""))
            return self.send_json(200, fsops.list_dir(d["id"], d["path"], q.get("path") or "/"))
        if method == "POST" and path == "/api/v1/fs/ticket":
            self.need(client, "files.read")
            b = self.body_json()
            d = self.folder(b.get("folder", ""))
            p = fsops.resolve(d["path"], b.get("path", ""))
            if not os.path.isfile(p):
                raise FsError(404, "File not found")
            t = secrets.token_hex(24)
            now = time.time()
            with a.lock:
                a.tickets = {k: v for k, v in a.tickets.items() if v["expires"] > now}
                a.tickets[t] = {"client": client["id"], "folder": d["id"], "path": b.get("path"), "expires": now + 60}
            host = self.headers.get("Host", "")
            if not host or any(not (c.isalnum() or c in ".:[]-") for c in host):
                host = f"{(local_ips() or ['127.0.0.1'])[0]}:{a.port}"
            return self.send_json(200, {"url": f"https://{host}/api/v1/fs/download?ticket={t}"})
        if method == "PUT" and path == "/api/v1/fs/upload":
            self.need(client, "files.write")
            d = self.writable(q.get("folder", ""))
            n = int(self.headers.get("Content-Length") or 0)
            name = q.get("name", "")
            digest = fsops.receive(d["path"], q.get("path") or "/", name, n, q.get("sha256", ""), self.rfile, q.get("overwrite") == "1")
            a.log(f"{client['name']} uploaded {name}")
            return self.send_json(201, {"name": name, "size": n, "sha256": digest, "verified": bool(q.get("sha256"))})
        if method == "POST" and path in ("/api/v1/fs/mkdir", "/api/v1/fs/rename", "/api/v1/fs/move", "/api/v1/fs/delete"):
            op = path.rsplit("/", 1)[-1]
            self.need(client, "files.delete" if op == "delete" else "files.write")
            b = self.body_json()
            d = self.writable(b.get("folder", ""))
            p = b.get("path") or "/"
            if op == "mkdir":
                fsops.mkdir(d["path"], p, b.get("name", ""))
            elif op == "rename":
                fsops.rename(d["path"], p, b.get("name", ""))
            elif op == "move":
                fsops.move(d["path"], p, b.get("target", "/"))
            else:
                fsops.trash(d["path"], p)
            a.log(f"{client['name']}: {op} {p}")
            return self.send_json(200, {"ok": True})
        if method == "GET" and path == "/api/v1/peers":
            return self.send_json(200, [])
        if method == "POST" and path == "/api/v1/unpair":
            store.remove_client(client["id"])
            a.log(f"{client['name']} unpaired itself")
            return self.send_json(200, {"ok": True})
        raise FsError(404, "Unknown endpoint")

    def need(self, client: dict, perm: str) -> None:
        if perm not in client["permissions"]:
            raise FsError(403, f"Missing permission {perm}. Allow it in CloudAx on the Chromebox (Share tab).")

    def folder(self, folder_id: str) -> dict:
        d = self.agent.store.find_dir(folder_id)
        if not d:
            raise FsError(404, "Shared folder not found")
        return d

    def writable(self, folder_id: str) -> dict:
        d = self.folder(folder_id)
        if d.get("readOnly"):
            raise FsError(403, "This folder is read-only")
        return d

    def download(self, q: dict) -> None:
        a = self.agent
        with a.lock:
            t = a.tickets.get(q.get("ticket", ""))
        if not t or t["expires"] < time.time():
            raise FsError(403, "Download link expired")
        client = next((c for c in a.store.get("clients") if c["id"] == t["client"]), None)
        if not client or "files.read" not in client["permissions"]:
            raise FsError(403, "Access revoked")
        d = self.folder(t["folder"])
        p = fsops.resolve(d["path"], t["path"])
        if not os.path.isfile(p):
            raise FsError(404, "File not found")
        size = os.path.getsize(p)
        start, end, status = 0, max(size - 1, 0), 200
        rng = self.headers.get("Range", "")
        if rng.startswith("bytes=") and size:
            a_, _, b_ = rng[6:].partition("-")
            start = int(a_ or 0)
            if b_:
                end = min(size - 1, int(b_))
            if start > end:
                raise FsError(416, "Bad range")
            status = 206
        length = end - start + 1 if size else 0
        self.send_response(status)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(length))
        self.send_header("Accept-Ranges", "bytes")
        if status == 206:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.send_header("Content-Disposition", "attachment; filename*=UTF-8''" + urllib.parse.quote(os.path.basename(p)))
        self.send_header("Connection", "close")
        self.end_headers()
        with open(p, "rb") as f:
            f.seek(start)
            left = length
            while left > 0:
                chunk = f.read(min(256 * 1024, left))
                if not chunk:
                    break
                self.wfile.write(chunk)
                left -= len(chunk)
        self.close_connection = True
        if start == 0:
            a.log(f"{client['name']} downloaded {os.path.basename(p)}")
