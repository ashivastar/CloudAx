"""Headless end-to-end test of the ChromeOS agent + client (no GTK needed).

Run:  python3 -m unittest discover -s chromeos/tests -v   (from the repo root)
Everything happens in a temporary HOME; the real config is not touched.
"""

import hashlib
import http.client
import os
import ssl
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

TMP = tempfile.mkdtemp(prefix="cloudax-test-")
os.environ["HOME"] = TMP
os.environ["XDG_DATA_HOME"] = os.path.join(TMP, "data")
os.environ["XDG_CONFIG_HOME"] = os.path.join(TMP, "config")

from cloudax.client import AgentError, Remote  # noqa: E402
from cloudax.identity import Identity  # noqa: E402
from cloudax.server import Agent  # noqa: E402
from cloudax.store import Store  # noqa: E402


def read(path, mode="rb"):
    with open(path, mode) as f:
        return f.read()


class AgentTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.share = os.path.join(TMP, "Shared")
        os.makedirs(os.path.join(cls.share, "Photos"))
        with open(os.path.join(cls.share, "hello.txt"), "w") as f:
            f.write("hello from the chromebox")
        cls.identity = Identity()
        cls.store = Store()
        cls.store.set("port", 47150)
        cls.folder = cls.store.add_dir(cls.share)
        cls.logs = []
        cls.agent = Agent(cls.store, cls.identity, cls.logs.append)
        assert cls.agent.start(bind="127.0.0.1"), cls.agent.error
        cls.port = cls.agent.port
        # pair as "another device"
        code = cls.store.new_code()
        r = Remote("127.0.0.1", cls.port, cls.identity.fingerprint).pair(code, "Test PC", "TEST-FP")
        cls.token = r["token"]
        cls.client_id = r["clientId"]

    @classmethod
    def tearDownClass(cls):
        cls.agent.stop()

    def c(self, pin=None):
        return Remote("127.0.0.1", self.port, self.identity.fingerprint if pin is None else pin, self.token)

    def test_01_info_and_pin(self):
        r = Remote("127.0.0.1", self.port)
        info = r.info()
        self.assertEqual(info["platform"], "chromeos")
        self.assertEqual(r.seen, self.identity.fingerprint)  # cert key == device fingerprint
        with self.assertRaises(AgentError):
            Remote("127.0.0.1", self.port, "0000-0000-0000-0000-0000-0000-0000-0000", self.token).device()

    def test_02_auth_and_read_only_default(self):
        with self.assertRaises(AgentError) as e:
            Remote("127.0.0.1", self.port, self.identity.fingerprint, "wrong").folders()
        self.assertEqual(e.exception.status, 401)
        d = self.c().device()
        self.assertEqual(sorted(d["permissions"]), ["diagnostics", "files.read"])
        with self.assertRaises(AgentError) as e:
            self.c().mkdir(self.folder["id"], "/", "nope")
        self.assertEqual(e.exception.status, 403)

    def test_03_list_and_download(self):
        names = sorted(x["name"] for x in self.c().list(self.folder["id"], "/"))
        self.assertEqual(names, ["Photos", "hello.txt"])
        dest = os.path.join(TMP, "dl.txt")
        self.c().download(self.folder["id"], "/hello.txt", dest)
        self.assertEqual(read(dest, "r"), "hello from the chromebox")

    def test_04_traversal_and_browser_refused(self):
        with self.assertRaises(AgentError) as e:
            self.c().list(self.folder["id"], "/../..")
        self.assertEqual(e.exception.status, 400)
        os.symlink("/etc", os.path.join(self.share, "escape"))
        with self.assertRaises(AgentError) as e:
            self.c().list(self.folder["id"], "/escape")
        self.assertEqual(e.exception.status, 403)
        os.remove(os.path.join(self.share, "escape"))
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        ctx.check_hostname, ctx.verify_mode = False, ssl.CERT_NONE
        conn = http.client.HTTPSConnection("127.0.0.1", self.port, context=ctx)
        conn.request("GET", "/api/v1/info", headers={"Origin": "https://evil.example"})
        self.assertEqual(conn.getresponse().status, 403)

    def test_05_write_ops_after_grant(self):
        self.store.set_permission(self.client_id, "files.write", True)
        self.store.set_permission(self.client_id, "files.delete", True)
        src = os.path.join(TMP, "up.bin")
        with open(src, "wb") as f:
            f.write(os.urandom(3 * 1024 * 1024 + 17))
        digest = self.c().upload(self.folder["id"], "/Photos", src)
        self.assertEqual(digest, hashlib.sha256(read(src)).hexdigest())
        self.assertEqual(read(os.path.join(self.share, "Photos", "up.bin")), read(src))
        self.c().mkdir(self.folder["id"], "/", "New")
        self.c().rename(self.folder["id"], "/hello.txt", "hi.txt")
        self.c().call("POST", "/api/v1/fs/move", {"folder": self.folder["id"], "path": "/hi.txt", "target": "/New"})
        self.assertTrue(os.path.exists(os.path.join(self.share, "New", "hi.txt")))
        self.c().delete(self.folder["id"], "/New/hi.txt")
        self.assertFalse(os.path.exists(os.path.join(self.share, "New", "hi.txt")))
        self.assertTrue(os.path.exists(os.path.join(TMP, "data", "Trash", "files", "hi.txt")))  # recoverable
        with self.assertRaises(AgentError) as e:
            self.c().mkdir(self.folder["id"], "/", "New")
        self.assertEqual(e.exception.status, 409)

    def test_06_bad_hash_rejected(self):
        conn_r = self.c()
        conn = conn_r._connect()
        body = b"tampered"
        conn.request("PUT", f"/api/v1/fs/upload?folder={self.folder['id']}&path=%2F&name=bad.txt&sha256={'0' * 64}",
                     body=body, headers=conn_r._headers({"Content-Length": str(len(body))}))
        self.assertEqual(conn.getresponse().status, 422)
        self.assertFalse(os.path.exists(os.path.join(self.share, "bad.txt")))

    def test_07_wrong_codes_then_lockout(self):
        self.store.new_code()
        for _ in range(4):
            with self.assertRaises(AgentError):
                Remote("127.0.0.1", self.port, self.identity.fingerprint).pair("AAAAAAAA", "x", "y")
        with self.assertRaises(AgentError) as e:
            Remote("127.0.0.1", self.port, self.identity.fingerprint).pair("AAAAAAAA", "x", "y")
        self.assertIn("Too many", str(e.exception))
        self.assertIsNone(self.store.code)


if __name__ == "__main__":
    unittest.main(verbosity=2)
