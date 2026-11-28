"""LAN discovery (protocol §7): UDP multicast 239.255.67.88:47101, TTL 1.

Note: in ChromeOS's Linux container, multicast usually doesn't cross the
container's NAT, so devices may not appear here; pairing by address works anyway.
"""

import json
import socket
import struct
import threading
import time

GROUP, PORT = "239.255.67.88", 47101


class Discovery:
    def __init__(self, identity, name, tls_port, on_change=lambda: None):
        self.identity, self.name, self.tls_port, self.on_change = identity, name, tls_port, on_change
        self.peers: dict = {}
        self.lock = threading.Lock()
        self.running = False
        self.error = None

    def start(self) -> None:
        if self.running:
            return
        self.running = True
        threading.Thread(target=self._run, name="cloudax-discovery", daemon=True).start()

    def stop(self) -> None:
        self.running = False

    def snapshot(self) -> list:
        with self.lock:
            return list(self.peers.values())

    def _run(self) -> None:
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            s.bind(("", PORT))
            s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, struct.pack("4sl", socket.inet_aton(GROUP), socket.INADDR_ANY))
            s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1)
            s.settimeout(1.0)
        except OSError as e:
            self.error = str(e)
            self.running = False
            return
        last = 0.0
        while self.running:
            now = time.time()
            if now - last >= 5:
                last = now
                msg = {"cloudax": 1, "id": self.identity.device_id, "name": self.name(), "platform": "chromeos", "appVersion": "0.1.0",
                       "fingerprint": self.identity.fingerprint, "port": 0, "tlsPort": self.tls_port()}
                try:
                    s.sendto(json.dumps(msg).encode(), (GROUP, PORT))
                except OSError:
                    pass
                with self.lock:
                    before = len(self.peers)
                    self.peers = {k: v for k, v in self.peers.items() if now - v["lastSeen"] < 20}
                    if len(self.peers) != before:
                        self.on_change()
            try:
                data, (ip, _) = s.recvfrom(2048)
            except (socket.timeout, OSError):
                continue
            try:
                j = json.loads(data)
            except ValueError:
                continue
            pid = str(j.get("id", ""))
            if j.get("cloudax") != 1 or not pid or pid == self.identity.device_id or len(pid) > 64:
                continue
            peer = {"id": pid, "name": str(j.get("name", ""))[:80], "platform": str(j.get("platform", ""))[:16],
                    "fingerprint": str(j.get("fingerprint", ""))[:64], "ip": ip, "tlsPort": int(j.get("tlsPort") or 0),
                    "lastSeen": time.time()}
            with self.lock:
                new = pid not in self.peers
                self.peers[pid] = peer
            if new:
                self.on_change()
        s.close()
