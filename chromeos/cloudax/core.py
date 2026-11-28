"""Everything except the UI: identity, settings, the agent (sharing), discovery,
paired devices this Chromebox can open, transfers. Used by the GTK app and by
`cloudax --headless`."""

import os
import threading
import time

from . import VERSION
from .client import AgentError, Remote
from .discovery import Discovery
from .identity import Identity
from .server import Agent
from .store import Store


def downloads_dir() -> str:
    d = os.path.join(os.path.expanduser("~"), "Downloads", "CloudAx")
    os.makedirs(d, exist_ok=True)
    return d


def unique_path(directory: str, name: str) -> str:
    stem, ext = os.path.splitext(name)
    p, i = os.path.join(directory, name), 1
    while os.path.exists(p):
        p, i = os.path.join(directory, f"{stem} ({i}){ext}"), i + 1
    return p


class Core:
    def __init__(self):
        self.identity = Identity()
        self.store = Store()
        self.logs: list = []
        self.listeners: list = []
        self.agent = Agent(self.store, self.identity, self.log)
        self.discovery = Discovery(self.identity, lambda: self.store.get("deviceName"), lambda: self.agent.port, self.notify)
        self.status: dict = {}       # deviceId -> dict
        self.transfers: list = []
        self.lock = threading.Lock()
        self._next = 1
        self._poll_now = threading.Event()
        self.running = False
        self.store.listeners.append(self.notify)

    # ------------------------------------------------------------ lifecycle
    def start(self) -> None:
        self.running = True
        self.discovery.start()
        if self.store.get("sharing"):
            self.agent.start()
        threading.Thread(target=self._poll_loop, name="cloudax-poll", daemon=True).start()

    def stop(self) -> None:
        self.running = False
        self.agent.stop()
        self.discovery.stop()

    def notify(self) -> None:
        for fn in list(self.listeners):
            try:
                fn()
            except Exception:
                pass

    def log(self, msg: str) -> None:
        with self.lock:
            self.logs.insert(0, (time.strftime("%H:%M"), msg))
            del self.logs[200:]
        self.notify()

    # ------------------------------------------------------------ sharing
    def set_sharing(self, on: bool) -> bool:
        self.store.set("sharing", on)
        ok = self.agent.start() if on else (self.agent.stop() or True)
        self.notify()
        return ok

    # ------------------------------------------------------------ devices this Chromebox opens
    def remote(self, r: dict) -> Remote:
        return Remote(r["host"], r["port"], r["fingerprint"], r["token"])

    def refresh_now(self) -> None:
        self._poll_now.set()

    def _poll_loop(self) -> None:
        while self.running:
            remotes = self.store.get("remotes")
            # Follow a device that moved to a new IP (same id and key, seen on the LAN).
            for p in self.discovery.snapshot():
                for r in remotes:
                    if p["id"] == r["deviceId"] and p["tlsPort"] and p["fingerprint"] == r["fingerprint"] and (p["ip"], p["tlsPort"]) != (r["host"], r["port"]):
                        r["host"], r["port"] = p["ip"], p["tlsPort"]
                        self.store.put_remote(r)
            threads = [threading.Thread(target=self._poll_one, args=(r,), daemon=True) for r in remotes]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
            self.notify()
            self._poll_now.wait(5)
            self._poll_now.clear()

    def _poll_one(self, r: dict) -> None:
        t0 = time.time()
        s = dict(self.status.get(r["deviceId"], {}))
        try:
            c = self.remote(r)
            d = c.device()
            f = c.folders()
            s.update(checked=True, online=True, revoked=False, error=None, latency=int((time.time() - t0) * 500), os=d.get("os", ""),
                     perms=d.get("permissions", []), folders=f, lastSeen=time.time())
            if d.get("name") and d["name"] != r["name"]:
                r["name"] = d["name"]
                self.store.put_remote(r)
        except AgentError as e:
            revoked = e.status == 401
            s.update(checked=True, online=revoked, revoked=revoked, latency=None,
                     error="This device removed this Chromebox's access. Remove it and pair again." if revoked else str(e))
            if revoked:
                s["perms"] = []
        self.status[r["deviceId"]] = s

    def probe(self, host: str, port: int):
        c = Remote(host, port)
        info = c.info()
        if info.get("service") != "cloudax-agent" or info.get("fingerprint") != c.seen:
            raise AgentError("That isn't a CloudAx device.")
        return info, c.seen

    def pair(self, host: str, port: int, fingerprint: str, code: str) -> dict:
        c = Remote(host, port, fingerprint)
        r = c.pair("".join(ch for ch in code.upper() if ch.isalnum()), self.store.get("deviceName") + " (ChromeOS)", self.identity.fingerprint)
        dev = r["device"]
        link = {"deviceId": dev["id"], "name": dev.get("name", "Device"), "platform": dev.get("platform", ""), "host": host, "port": port,
                "fingerprint": fingerprint, "token": r["token"], "pairedAt": int(time.time() * 1000)}
        self.store.put_remote(link)
        self.log(f"Paired with {link['name']}")
        self.refresh_now()
        return link

    def forget(self, device_id: str) -> None:
        r = next((x for x in self.store.get("remotes") if x["deviceId"] == device_id), None)
        if not r:
            return

        def bye():
            try:
                self.remote(r).unpair()
            except AgentError:
                pass
        threading.Thread(target=bye, daemon=True).start()
        self.store.remove_remote(device_id)
        self.status.pop(device_id, None)
        self.log(f"Removed {r['name']}")

    def link(self, device_id: str) -> dict | None:
        return next((x for x in self.store.get("remotes") if x["deviceId"] == device_id), None)

    # ------------------------------------------------------------ transfers
    def _add_transfer(self, **kw) -> dict:
        with self.lock:
            t = {"id": self._next, "done": 0, "state": "running", "error": None, "cancel": False, **kw}
            self._next += 1
            self.transfers.insert(0, t)
        self.notify()
        return t

    def _progress(self, t: dict, done: int, total: int) -> None:
        t["done"], t["total"] = done, total or t.get("total", 0)
        now = time.time()
        if now - t.get("_last", 0) > 0.25:
            t["_last"] = now
            self.notify()

    def download(self, device_id: str, folder: str, path: str, name: str, size: int, done_cb=None) -> None:
        r = self.link(device_id)
        t = self._add_transfer(upload=False, name=name, device=r["name"], total=size)

        def run():
            dest = unique_path(downloads_dir(), name)
            try:
                self.remote(r).download(folder, path, dest, lambda d, tot: self._progress(t, d, tot), lambda: t["cancel"])
                t.update(state="done", savedTo=dest)
                self.log(f"Downloaded {name} from {r['name']}")
            except AgentError as e:
                t.update(state="canceled" if t["cancel"] else "failed", error=str(e))
            self.notify()
            if done_cb:
                done_cb()
        threading.Thread(target=run, daemon=True).start()

    def upload(self, device_id: str, folder: str, parent: str, src: str, done_cb=None) -> None:
        r = self.link(device_id)
        t = self._add_transfer(upload=True, name=os.path.basename(src), device=r["name"], total=os.path.getsize(src))

        def run():
            try:
                self.remote(r).upload(folder, parent, src, lambda d, tot: self._progress(t, d, tot), lambda: t["cancel"])
                t.update(state="done", done=t["total"])
                self.log(f"Uploaded {t['name']} to {r['name']} (SHA-256 verified)")
            except AgentError as e:
                t.update(state="canceled" if t["cancel"] else "failed", error=str(e))
            self.notify()
            if done_cb:
                done_cb()
        threading.Thread(target=run, daemon=True).start()

    def about(self) -> dict:
        return {"version": VERSION, "fingerprint": self.identity.fingerprint, "deviceId": self.identity.device_id}
