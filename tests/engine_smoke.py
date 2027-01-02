"""Integration probe for a built Rivulo and its pinned engine. No external HTTP."""
import base64
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import hashlib
import json
import queue
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXTENSION = ROOT / "vendor/rivulo-extension/extension"
DATA = hashlib.shake_256(b"rivulo").digest(8 * 1024 * 1024)


def hidden_startup():
    """Let Windows run persistence checks without showing the initial window."""
    if os.name != "nt":
        return None
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = subprocess.SW_HIDE
    return info


class Source(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/missing" or (self.path == "/retry" and not self.server.available.is_set()):
            self.send_error(404)
            return
        match = re.fullmatch(r"bytes=(\d+)-(\d*)", self.headers.get("Range", ""))
        start, end = 0, len(DATA) - 1
        if match:
            start = int(match[1])
            end = min(end, int(match[2] or end))
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{end}/{len(DATA)}")
        else:
            self.send_response(200)
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(end - start + 1))
        self.send_header("ETag", '"rivulo-1"')
        self.end_headers()
        self.server.requests.append((start, end))
        try:
            for pos in range(start, end + 1, 32768):
                self.wfile.write(DATA[pos:min(pos + 32768, end + 1)])
                if self.path == "/controlled" and pos == start:
                    # Keep this request observable until the queue reports its live connection.
                    if not self.server.release_body.wait(timeout=45):
                        return
                if self.path == "/slow":
                    time.sleep(0.025)
        except (ConnectionError, TimeoutError):
            pass  # The engine closes the original connection on pause/cancel.


class QueueClient:
    def __init__(self, root):
        self.events = queue.Queue()
        env = dict(os.environ, RIVULO_STATE_DIR=str(root), NO_PROXY="127.0.0.1")
        self.process = subprocess.Popen([EXE, "queue"], cwd=ROOT, env=env,
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding="utf8")
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()

    def read(self):
        for line in self.process.stdout:
            self.events.put(json.loads(line))
        self.events.put(None)

    def send(self, op, **kw):
        print(json.dumps(dict(op=op, **kw)), file=self.process.stdin, flush=True)

    def until(self, *, timeout=20, **fields):
        deadline = time.monotonic() + timeout
        while (remaining := deadline - time.monotonic()) > 0:
            try:
                event = self.events.get(timeout=remaining)
            except queue.Empty:
                break
            if event is None or ("id" not in event and event.get("error")):
                raise AssertionError(event)
            if event.get("status") == "failed" and fields.get("status") != "failed":
                raise AssertionError(event)
            if all(event.get(k) == v for k, v in fields.items()):
                return event
        raise AssertionError(fields)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.stdin.close()
        self.process.wait(timeout=15)
        self.reader.join()
        self.process.stdout.close()
        if self.process.returncode:
            raise AssertionError(self.process.returncode)


class EngineTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="rivulo test ")
        self.addCleanup(tmp.cleanup)
        self.dest = Path(tmp.name) / "下载 文件.bin"
        server = ThreadingHTTPServer(("127.0.0.1", 0), Source)
        self.available = server.available = threading.Event()
        self.release_body = server.release_body = threading.Event()
        self.addCleanup(self.release_body.set)
        self.requests = server.requests = []
        self.addCleanup(server.server_close)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.shutdown)
        self.base = f"http://127.0.0.1:{server.server_port}"

    def invoke(self, path, action=None, ok=True):
        args = ["probe" if action else "download", self.base + path, self.dest]
        if action:
            args.append(action)
        env = dict(os.environ, RIVULO_STATE_DIR=str(self.dest.parent / "测试状态"),
                   NO_PROXY="127.0.0.1", no_proxy="127.0.0.1")
        run = subprocess.run([EXE, *args], cwd=ROOT, env=env, capture_output=True,
                             timeout=30, text=True, errors="replace")
        log = run.stdout + run.stderr
        self.assertEqual(run.returncode, 0 if ok else 1, log)
        return log

    def verify_file(self):
        self.assertEqual(hashlib.sha256(self.dest.read_bytes()).digest(),
                         hashlib.sha256(DATA).digest())

    def test_inbox(self):
        root = self.dest.parent / "state"
        env = dict(os.environ, RIVULO_STATE_DIR=str(root))

        def send(*args, data=b""):
            return subprocess.run([EXE, *args], input=data, env=env, timeout=10,
                                  stdout=subprocess.PIPE, check=True).stdout

        send("add", self.base + "/cli")
        data = json.dumps({"url": self.base + "/browser"}).encode()
        manifest = json.loads((EXTENSION / "manifest.json").read_text("utf8"))
        key = base64.b64decode(manifest["key"], validate=True)
        digest = hashlib.sha256(key).hexdigest()[:32]
        extension_id = "".join(chr(ord("a") + int(n, 16)) for n in digest)
        origin = "chrome-extension://" + extension_id + "/"
        self.assertIn(origin, (ROOT / "src/app/desktop.cppm").read_text("utf8"))
        for size, file in manifest["icons"].items():
            png = (EXTENSION / file).read_bytes()
            self.assertEqual(png[16:24], int(size).to_bytes(4, "big") * 2)
        result = send(origin,
                      data=len(data).to_bytes(4, sys.byteorder) + data)
        self.assertEqual(int.from_bytes(result[:4], sys.byteorder), len(result) - 4)
        self.assertTrue(json.loads(result[4:])["queued"])
        def native(message, caller=origin):
            payload = json.dumps(message).encode()
            frame = send(caller, data=len(payload).to_bytes(4, sys.byteorder) + payload)
            return json.loads(frame[4:])
        self.assertEqual(native({"op": "ping"}), {"protocol": 1, "running": False})
        chrome_store = "chrome-extension://ekiigopgflgldpmhahaekgaikohpkmop/"
        edge_store = "chrome-extension://jodppeimahjgpgcchmcaapiocmjkhhje/"
        self.assertEqual(len({chrome_store, edge_store, origin}), 3)
        for caller, path in [(chrome_store, "/store"), (edge_store, "/edge")]:
            self.assertEqual(native({"op": "ping"}, caller), {"protocol": 1, "running": False})
            self.assertEqual(native({"op": "review", "link": self.base + "/offline"}, caller),
                             {"status": "offline"})
            self.assertTrue(native({"op": "send", "url": self.base + path}, caller)["queued"])
        self.assertEqual(native({"op": "capture", "link": self.base + "/offline"}), {"status": "offline"})
        self.assertFalse(native({"op": "unknown", "url": self.base + "/unknown"})["queued"])
        self.assertFalse(native({"op": "send", "url": "file:///manual", "launch": True})["queued"])
        firefox = json.loads((EXTENSION / "manifest.firefox.json").read_text("utf8"))
        for variant in [manifest, firefox]:
            self.assertEqual(variant["action"]["default_popup"], "popup.html")
            self.assertEqual(set(variant["permissions"]), {"nativeMessaging", "contextMenus", "downloads", "storage"})
            self.assertEqual(variant["content_scripts"][0]["js"], ["download-url.js", "links.js"])
            for name in ["popup.html", "popup.css", "popup.js", "background.js", "download-url.js", "links.js"]:
                self.assertTrue((EXTENSION / name).is_file())
                self.assertIn('"' + name + '"', (ROOT / "src/app/desktop.cppm").read_text("utf8"))
        self.assertEqual(firefox["icons"], manifest["icons"])
        self.assertEqual(firefox["background"]["scripts"], ["download-url.js", manifest["background"]["service_worker"]])
        addon_id = firefox["browser_specific_settings"]["gecko"]["id"]
        payload = json.dumps({"url": self.base + "/firefox"}).encode()
        # A matching scheme alone, copied suffixes, or the wrong host manifest
        # must never authorize a native message or queue its URL.
        for args in [("chrome-extension://" + "a" * 32 + "/",),
                     (chrome_store[:-2] + "a/",),
                     (edge_store[:-2] + "a/",),
                     (origin + "extra",), (origin[:-1] + ".invalid/",),
                     (str(root / "other.json"), addon_id),
                     (str(root / "io.github.farnaherry.rivulo.json"), "unrelated@example.org")]:
            refused = subprocess.run([EXE, *args], env=env, input=len(payload).to_bytes(4, sys.byteorder) + payload,
                                     capture_output=True, timeout=10)
            self.assertNotEqual(refused.returncode, 0)
            self.assertEqual(refused.stdout, b"")
        reply = send(str(root / "io.github.farnaherry.rivulo.json"), addon_id,
                     data=len(payload).to_bytes(4, sys.byteorder) + payload)
        self.assertEqual(int.from_bytes(reply[:4], sys.byteorder), len(reply) - 4)
        self.assertTrue(json.loads(reply[4:])["queued"])
        requests = [
            dict(id=1, method="initialize"), dict(method="notifications/initialized"),
            dict(id=2, method="tools/list"),
            *[dict(id=i, method="tools/call", params=dict(name="propose_download",
                                                         arguments=dict(url=url)))
              for i, url in [(3, self.base + "/mcp"), (4, "file:///local")]]
        ]
        result = send("mcp", data="".join(json.dumps(dict(jsonrpc="2.0", **r)) + "\n"
                                          for r in requests).encode())
        replies = list(map(json.loads, result.splitlines()))
        self.assertEqual([r["id"] for r in replies], [1, 2, 3, 4])
        manifest = (ROOT / "mcpp.toml").read_text(encoding="utf-8")
        version = re.search(r'^version\s*=\s*"([^"]+)"', manifest, re.MULTILINE).group(1)
        self.assertEqual(replies[0]["result"]["serverInfo"]["version"], version)
        self.assertEqual(replies[1]["result"]["tools"][0]["name"], "propose_download")
        self.assertIn("error", replies[3])
        pending = list((root / "inbox").iterdir())
        manual = [p for p in pending if p.name.endswith(".manual.url")]
        self.assertCountEqual([p.read_text() for p in manual],
                              [self.base + "/" + name for name in ("browser", "store", "edge", "firefox")])
        self.assertCountEqual([p.read_text() for p in pending if p not in manual],
                              [self.base + "/cli", self.base + "/mcp"])
        self.assertEqual(self.requests, [])
        self.assertFalse((root / "rivulo.db").exists())

    def test_download(self):
        output = self.invoke("/file")
        self.assertIn(f"complete {len(DATA)}/{len(DATA)}", output)
        self.verify_file()

    def test_background_queue(self):
        second = self.dest.with_name("second.bin")
        with QueueClient(self.dest.parent / "state") as client:
            # Keep the 8 MiB file on one connection despite the default split limit of 64.
            client.send("add", url=self.base + "/controlled", path=str(self.dest),
                        options={"min-split-size": "16M"})
            client.until(id=1, status="downloading", connections=1)
            client.send("add", url=self.base + "/slow", path=str(second))
            client.until(id=2, status="downloading")
            client.send("pause", id=1)
            self.assertEqual(client.until(id=1, status="paused")["connections"], 0)
            self.assertEqual(client.until(id=2, status="complete")["connections"], 0)
            client.send("forget", id=2)
            client.until(forgotten=2)
            client.send("resume", id=1)
            client.until(id=1, status="downloading", connections=1)
            self.release_body.set()
            self.assertEqual(client.until(id=1, status="complete")["connections"], 0)
        self.verify_file()
        self.assertEqual(second.read_bytes(), DATA)
        with closing(sqlite3.connect(self.dest.parent / "state/rivulo.db")) as conn:
            task = json.loads(conn.execute("SELECT payload FROM tasks WHERE id=1").fetchone()[0])
            self.assertEqual(task["options"]["split"], "64")

    def test_pause_resume(self):
        output = self.invoke("/slow", "pause")
        self.assertRegex(output, r"(?s)downloading [1-9]\d*/.*paused .*complete ")
        self.verify_file()

    def desktop(self, root, page="settings"):
        if sys.platform == "darwin" and not any(p.suffix == ".app" for p in EXE.parents):
            self.skipTest("macOS notifications require Rivulo.app/Contents/MacOS/rivulo")
        env = dict(os.environ, RIVULO_STATE_DIR=str(root), RIVULO_UI_SMOKE=page)
        # Keep one real visible startup with a populated task list.
        subprocess.run([EXE], cwd=ROOT, env=env, check=True, timeout=25,
                       startupinfo=None if page == "tasks" else hidden_startup())

    @unittest.skipIf(sys.platform.startswith("linux") and not os.getenv("DISPLAY"), "needs Xvfb or desktop")
    def test_desktop_task_history(self):
        root = self.dest.parent / "history-state"
        root.mkdir()
        db = root / "rivulo.db"
        rows = [(i, json.dumps(dict(url=self.base + "/fixture", path=str(root / f"archive-{i:04}.zip"),
                                   gid="", state=3, completed=i, total=i, error="", options={})))
                for i in range(1, 1201)]
        with closing(sqlite3.connect(db)) as conn, conn:
            conn.execute("CREATE TABLE tasks(id INTEGER PRIMARY KEY AUTOINCREMENT, payload TEXT NOT NULL)")
            conn.executemany("INSERT INTO tasks VALUES(?,?)", rows)
        self.desktop(root, "tasks")
        with closing(sqlite3.connect(db)) as conn:
            self.assertEqual(conn.execute("SELECT id, payload FROM tasks ORDER BY id").fetchall(), rows)

    @unittest.skipIf(sys.platform.startswith("linux") and not os.getenv("DISPLAY"), "needs Xvfb or desktop")
    def test_desktop_preferences_upgrade(self):
        root = self.dest.parent / "old-state"
        root.mkdir()
        db = root / "rivulo.db"
        settings = root / "settings.json"
        task = json.dumps(dict(url=self.base + "/fixture", path=str(self.dest), gid="",
                               state=3, completed=42, total=42, error="", options={"split": "2"}))
        prefs = (1, 2, str(root / "下载"), 5, 0, 1)
        with closing(sqlite3.connect(db)) as conn, conn:
            conn.execute("CREATE TABLE tasks(id INTEGER PRIMARY KEY AUTOINCREMENT, payload TEXT NOT NULL)")
            conn.execute("INSERT INTO tasks VALUES(7,?)", (task,))
            conn.execute("CREATE TABLE preferences(id,appearance,folder,connections,tray,notifications)")
            conn.execute("INSERT INTO preferences VALUES(?,?,?,?,?,?)", prefs)
        with QueueClient(root) as client:
            self.assertEqual(client.until(id=7, status="complete")["completed"], 42)
        self.assertFalse(settings.exists())
        self.desktop(root)
        doc = json.loads(settings.read_bytes())
        self.assertEqual(doc["download"]["connectionsPerDownload"], 5)
        self.assertEqual(doc["download"]["directory"], prefs[2])
        self.assertFalse(doc["behavior"]["closeToTray"])
        self.assertEqual(doc["appearance"], dict(theme="dark", language="system"))
        with closing(sqlite3.connect(db)) as conn, conn:
            self.assertEqual(conn.execute("SELECT * FROM preferences").fetchone(), prefs)
            self.assertEqual(conn.execute("SELECT payload FROM tasks WHERE id=7").fetchone()[0], task)
            conn.execute("ALTER TABLE preferences ADD COLUMN language DEFAULT 1")
            conn.execute("ALTER TABLE preferences ADD COLUMN extra")
            conn.execute("UPDATE preferences SET extra=?", (json.dumps(dict(tries=7, peers=27)),))
        settings.unlink()
        self.desktop(root)
        doc = json.loads(settings.read_bytes())
        self.assertEqual(doc["appearance"]["language"], "zh-CN")
        self.assertEqual(doc["network"]["maxTries"], 7)
        self.assertEqual(doc["bittorrent"]["maxPeers"], 27)

    @unittest.skipIf(sys.platform.startswith("linux") and not os.getenv("DISPLAY"), "needs Xvfb or desktop")
    def test_desktop_settings(self):
        root = self.dest.parent / "新状态"
        settings = root / "settings.json"
        self.desktop(root)
        default = json.loads(settings.read_bytes())
        self.assertEqual(default["version"], 1)
        self.assertEqual(default["behavior"]["homePage"], "all")
        self.assertEqual(default["behavior"]["pageSize"], 20)
        self.assertTrue(default["behavior"]["closeToTray"])
        self.assertTrue(default["behavior"]["checkUpdates"])
        self.assertNotIn("minimizeToTray", default["behavior"])
        self.assertEqual(default["download"]["connectionsPerDownload"], 64)
        self.assertEqual(default["bittorrent"]["seedMinutes"], -1)
        self.assertEqual(default["bittorrent"]["uploadSlots"], 4)
        self.assertTrue(default["bittorrent"]["dht"])
        self.assertEqual(default["ed2k"], dict(maxConnections=100, uploadSlots=3,
                                               portMapping=True, previewPriority=False))
        with closing(sqlite3.connect(root / "rivulo.db")) as conn:
            self.assertFalse(conn.execute("PRAGMA table_info(preferences)").fetchall())
        settings.write_bytes(b'{"behavior":{"checkUpdates":false,"pageSize":50}}')
        self.desktop(root, "about")
        self.assertEqual(json.loads(settings.read_bytes())["behavior"]["pageSize"], 50)
        self.assertFalse(json.loads(settings.read_bytes())["behavior"]["checkUpdates"])
        self.assertFalse((root / "updates").exists())

    @unittest.skipIf(sys.platform.startswith("linux") and not os.getenv("DISPLAY"), "needs Xvfb or desktop")
    def test_system_open(self):
        if sys.platform == "darwin" and not any(p.suffix == ".app" for p in EXE.parents):
            self.skipTest("requires the packaged macOS app")
        root = self.dest.parent / "system-open"
        root.mkdir()
        settings = root / "settings.json"
        settings.write_text(json.dumps({"behavior": {"homePage": "monitor"}}))
        env = dict(os.environ, RIVULO_STATE_DIR=str(root), RIVULO_UI_SMOKE="1")
        torrent = root / "测试 example.TORRENT"
        torrent.write_bytes(b"de")
        magnet = "magnet:?xt=urn:btih:" + "a" * 40 + "&dn=test.torrent"
        ed2k = "ed2k://|file|example.bin|1|" + "a" * 32 + "|/"

        def invoke(*args):
            return subprocess.run([EXE, *args], env=env, capture_output=True, timeout=20,
                                  startupinfo=hidden_startup()).returncode

        for bad in [self.base + "/file", "ed2k://|server|example.org|1000|/", str(settings),
                    str(root / "missing.torrent"), "file:///bad%zz.torrent", magnet + "\ninvalid"]:
            self.assertNotEqual(invoke("--open", bad), 0)
        self.assertNotEqual(invoke("add", magnet), 0)
        self.assertFalse(list((root / "inbox").glob("*")))
        # One cold start plus three forwarded launches, like opening a selection
        # in the file manager. All four requests must survive until confirmed.
        requests = [("--open", str(torrent)), (torrent.as_uri(),), (magnet,),
                    ("--open", ed2k.replace("|", "%7C"))]
        with ThreadPoolExecutor(max_workers=len(requests)) as pool:
            launches = [pool.submit(invoke, *args) for args in requests]
            for args, launch in zip(requests, launches):
                self.assertEqual(launch.result(), 0, args)
        pending = [p.read_text(encoding="utf8") for p in (root / "inbox").glob("*.open")]
        self.assertCountEqual(pending, [str(torrent), str(torrent), magnet, ed2k])
        self.assertEqual(json.loads(settings.read_bytes())["behavior"]["homePage"], "monitor")
        with closing(sqlite3.connect(root / "rivulo.db")) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM tasks").fetchone()[0], 0)

    def test_engine_monitor(self):
        with QueueClient(self.dest.parent / "monitor") as client:
            def engine(op, state="running", blocked=False):
                client.send("engine_" + op)
                return client.until(engine=state, blocked=blocked)

            # Inspection alone must not launch an idle engine.
            self.assertNotIn("pid", engine("status", "stopped"))
            info = engine("start")
            self.assertTrue(info["version"])
            self.assertGreater(info["pid"], 0)
            self.assertGreater(info["port"], 0)
            self.assertEqual(info["active"], 0)
            self.assertEqual(info["downloadSpeed"], 0)
            self.assertEqual(info["uploadSpeed"], 0)
            self.assertNotIn("secret", info)
            self.assertEqual(engine("status")["pid"], info["pid"])
            client.send("add", url=self.base + "/slow", path=str(self.dest))
            while client.until(id=1, status="downloading")["completed"] < 1048576:
                pass
            self.assertEqual(engine("stop", blocked=True)["pid"], info["pid"])
            self.assertEqual(engine("restart", blocked=True)["active"], 1)
            client.send("pause_all")
            client.until(id=1, status="paused")
            restarted = engine("restart")
            self.assertNotEqual(restarted["pid"], info["pid"])
            self.assertEqual(restarted["active"], 0)
            engine("stop", "stopped")
            engine("status", "stopped")
            self.requests.clear()
            client.send("resume_all")
            client.until(id=1, status="complete")
            self.assertTrue(any(start > 0 for start, _ in self.requests))
            engine("stop", "stopped")
        self.verify_file()

    def test_restart_and_history(self):
        state = self.dest.parent / "state"
        with QueueClient(state) as client:
            client.send("add", url=self.base + "/slow", path=str(self.dest))
            while client.until(id=1, status="downloading")["completed"] < 1048576:
                pass
            client.send("pause", id=1)
            paused = client.until(id=1, status="paused")
        with QueueClient(state) as client:
            restored = client.until(id=1, status="paused")
            self.assertEqual(restored["completed"], paused["completed"])
            self.requests.clear()
            client.send("resume", id=1)
            client.until(id=1, status="complete")
            self.assertTrue(any(start > 0 for start, _ in self.requests), self.requests)
        with QueueClient(state) as client:
            client.until(id=1, status="complete")
            client.send("forget", id=1)
            client.until(forgotten=1)
        with QueueClient(state) as client:
            client.send("add", url=self.base + "/file", path=str(self.dest.with_suffix(".other")))
            self.assertEqual(client.until()["id"], 2)
            client.until(id=2, status="complete")
        self.verify_file()

    def test_cancel(self):
        self.assertIn("removed ", self.invoke("/slow", "cancel"))
        self.assertTrue(self.dest.exists())

    def test_remove_keeps_file(self):
        self.invoke("/file", "remove")
        self.verify_file()

    def test_forget_with_files(self):
        state = self.dest.parent / "state"
        with QueueClient(state) as client:
            client.send("add", url=self.base + "/file", path=str(self.dest))
            client.until(id=1, status="complete")
        with QueueClient(state) as client:
            client.until(id=1, status="complete")
            client.send("forget", id=1, deleteFiles=True)
            client.until(forgotten=1)
        self.assertFalse(self.dest.exists())

    def test_forget_protects_replaced_file(self):
        with QueueClient(self.dest.parent / "state") as client:
            client.send("add", url=self.base + "/file", path=str(self.dest))
            client.until(id=1, status="complete")
            self.dest.write_bytes(b"replacement")
            client.send("forget", id=1, deleteFiles=True)
            with self.assertRaisesRegex(AssertionError, "Cannot verify"):
                client.until(forgotten=1)
            client.send("forget", id=1)
            client.until(forgotten=1)
        self.assertEqual(self.dest.read_bytes(), b"replacement")

    def test_forget_only_listed_files(self):
        state = self.dest.parent / "state"
        with QueueClient(state) as client:
            client.send("add", url=self.base + "/file", path=str(self.dest))
            client.until(id=1, status="complete")
        folder = self.dest.parent / "bundle"
        folder.mkdir()
        payload = folder / "first.bin"
        self.dest.rename(payload)
        extra = folder / "other.txt"
        extra.write_bytes(b"unrelated")
        with closing(sqlite3.connect(state / "rivulo.db")) as db:
            row = json.loads(db.execute("SELECT payload FROM tasks WHERE id=1").fetchone()[0])
            row.update(path=str(folder), url="magnet:?xt=test", torrentResolved=True)
            row["files"][0]["name"] = "bundle/first.bin"
            db.execute("UPDATE tasks SET payload=? WHERE id=1", (json.dumps(row),))
            db.commit()
        with QueueClient(state) as client:
            client.until(id=1, status="complete")
            client.send("forget", id=1, deleteFiles=True)
            client.until(forgotten=1)
        self.assertFalse(payload.exists())
        self.assertEqual(extra.read_bytes(), b"unrelated")

    def test_missing(self):
        self.assertIn("failed ", self.invoke("/missing", ok=False))

    def test_batch_controls(self):
        state = self.dest.parent / "state"
        with QueueClient(state) as client:
            client.send("add", url=self.base + "/slow", path=str(self.dest))
            client.until(id=1, status="downloading")
            client.send("pause_all")
            client.until(id=1, status="paused")
            client.send("add", url=self.base + "/slow", path=str(self.dest.with_suffix(".cancelled")))
            client.until(id=2, status="downloading")
            client.send("cancel", id=2)
            client.until(id=2, status="removed")
            client.send("add", url=self.base + "/retry", path=str(self.dest.with_suffix(".retry")))
            client.until(id=3, status="failed")
            self.available.set()
            client.send("retry_failed")
            client.until(id=3, status="complete")
        with QueueClient(state) as client:
            client.until(id=1, status="paused")
            client.until(id=2, status="removed")
            client.send("resume_all")
            client.until(id=1, status="complete")
        self.verify_file()

    def test_retry_after_error(self):
        with QueueClient(self.dest.parent / "state") as client:
            client.send("add", url=self.base + "/retry", path=str(self.dest))
            client.until(id=1, status="failed")
            self.available.set()
            client.send("retry", id=1)
            client.until(id=1, status="complete")
        self.verify_file()

    def test_existing_file(self):
        self.dest.write_bytes(b"keep")
        self.assertIn("new output file", self.invoke("/file", ok=False))
        self.assertEqual(self.dest.read_bytes(), b"keep")

    def test_options_and_mirror(self):
        with QueueClient(self.dest.parent / "state") as client:
            client.send("add", url=self.base + "/file", path=str(self.dest),
                        options={"mirrors": self.base + "/other", "split": "2",
                                 "max-tries": "3", "timeout": "45", "retry-wait": "1",
                                 "min-split-size": "2M", "ed2k-preview-priority": "true",
                                 "checksum": "sha-256=" + hashlib.sha256(DATA).hexdigest()})
            client.until(id=1, status="complete")
            client.send("add", url=self.base + "/file", path=str(self.dest.with_suffix(".bad")),
                        options={"split": "0"})
            client.until(id=2, status="failed")
        self.verify_file()

    def test_private_torrent(self):
        pieces = b"".join(hashlib.sha1(DATA[i:i+262144]).digest()
                          for i in range(0, len(DATA), 262144))
        info = (b"d6:lengthi8388608e4:name8:seed.bin12:piece lengthi262144e6:pieces640:"
                + pieces + b"7:privatei1ee")
        torrent = self.dest.with_suffix(".torrent")
        seed = (self.base + "/seed.bin").encode()
        torrent.write_bytes(b"d4:info" + info + b"8:url-list" +
                            str(len(seed)).encode() + b":" + seed + b"e")
        with QueueClient(self.dest.parent / "state") as client:
            client.send("add", url=str(torrent), path=str(self.dest),
                        options={"seed-time": "0", "bt-max-peers": "30", "bt-max-uploads-per-torrent": "2",
                                 "bt-first-last-piece-first": "true", "enable-dht": "false",
                                 "enable-peer-exchange": "false", "bt-enable-lpd": "false"})
            # The first BT request can spend 30 s starting libtorrent. Keep
            # rejecting every RPC error, including a late tellStatus reply.
            client.until(id=1, status="complete", timeout=45)
        self.assertEqual(self.dest.with_name("seed.bin").read_bytes(), DATA)
        with closing(sqlite3.connect(self.dest.parent / "state" / "rivulo.db")) as db:
            saved = json.loads(db.execute("SELECT payload FROM tasks WHERE id=1").fetchone()[0])
            self.assertTrue(saved["torrentResolved"])
            self.assertEqual(saved["options"]["bt-max-uploads-per-torrent"], "2")
            self.assertEqual(saved["options"]["enable-dht"], "false")
            self.assertEqual(Path(saved["path"]), self.dest.with_name("seed.bin"))
        with QueueClient(self.dest.parent / "state") as client:
            client.until(id=1, status="complete")
            client.send("forget", id=1, deleteFiles=True)
            client.until(forgotten=1)
        self.assertTrue(torrent.exists())
        self.assertFalse(self.dest.with_name("seed.bin").exists())

    def test_cookies_and_redirect(self):
        received = []
        payload = b"private-release-body" * 100

        class Cdn(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                received.append(("cdn", self.headers.get("Cookie"), self.path))
                self.send_response(200)
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

        class Auth(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                cookie = self.headers.get("Cookie")
                received.append(("auth", cookie, self.path))
                if cookie and "user_session=rivulo-secret" in cookie:
                    self.send_response(302)
                    self.send_header("Location", f"http://localhost:{cdn.server_port}/signed-asset")
                    self.end_headers()
                else:
                    self.send_error(404)

        cdn = ThreadingHTTPServer(("127.0.0.1", 0), Cdn)
        auth = ThreadingHTTPServer(("127.0.0.1", 0), Auth)
        self.addCleanup(cdn.server_close)
        self.addCleanup(auth.server_close)
        threading.Thread(target=cdn.serve_forever, daemon=True).start()
        threading.Thread(target=auth.serve_forever, daemon=True).start()
        self.addCleanup(cdn.shutdown)
        self.addCleanup(auth.shutdown)

        state = self.dest.parent / "state"
        jar = self.dest.with_name("cookies.txt")
        jar.write_text("# Netscape HTTP Cookie File\n"
                       "#HttpOnly_127.0.0.1\tFALSE\t/\tFALSE\t0\tuser_session\trivulo-secret\n",
                       encoding="utf8")
        private_url = f"http://127.0.0.1:{auth.server_port}/private/release/asset.bin"
        out_task = self.dest.with_name("task-cookie.bin")
        out_site = self.dest.with_name("site-cookie.bin")
        out_anon = self.dest.with_name("anon.bin")

        with QueueClient(state) as client:
            # 1) Without cookies, private endpoint returns 404.
            client.send("add", url=private_url, path=str(out_anon), options={"max-tries": "1"})
            client.until(id=1, status="failed")
            # 2) Explicit per-task load-cookies works and does not leak to localhost redirect target.
            received.clear()
            client.send("add", url=private_url, path=str(out_task),
                        options={"load-cookies": str(jar), "max-tries": "1"})
            client.until(id=2, status="complete")
            self.assertEqual(out_task.read_bytes(), payload)
            self.assertTrue(any(host == "auth" and c and "user_session=rivulo-secret" in c
                                for host, c, _ in received))
            self.assertTrue(any(host == "cdn" and c is None for host, c, _ in received))
            # 3) Missing cookie file is rejected cleanly.
            client.send("add", url=private_url, path=str(self.dest.with_name("bad-cookie.bin")),
                        options={"load-cookies": str(jar.with_name("missing.txt"))})
            client.until(id=3, status="failed")

        # 4) Site-level cookie file matches automatically without persisting its path in rivulo.db.
        site_dir = state / "cookies"
        site_dir.mkdir(parents=True)
        (site_dir / "127.0.0.1.txt").write_bytes(jar.read_bytes())
        received.clear()
        with QueueClient(state) as client:
            # Consume replayed history before checking the site-cookie download.
            client.until(id=1, status="failed")
            client.until(id=2, status="complete")
            client.until(id=3, status="failed")
            client.send("add", url=private_url, path=str(out_site), options={"max-tries": "1"})
            client.until(id=4, status="complete")
        self.assertEqual(out_site.read_bytes(), payload)
        self.assertTrue(any(host == "auth" and c and "user_session=rivulo-secret" in c
                            for host, c, _ in received))
        self.assertTrue(any(host == "cdn" and c is None for host, c, _ in received))
        with closing(sqlite3.connect(state / "rivulo.db")) as db:
            saved = json.loads(db.execute("SELECT payload FROM tasks WHERE id=4").fetchone()[0])
            self.assertNotIn("load-cookies", saved["options"])


if __name__ == "__main__":
    if len(sys.argv) > 1:
        EXE = Path(sys.argv.pop(1)).resolve()
    else:
        name = "rivulo.exe" if os.name == "nt" else "rivulo"
        builds = list((ROOT / "target").glob(f"*/*/bin/{name}"))
        if len(builds) != 1:
            raise SystemExit("Run mcpp build, then specify the path to the Rivulo executable.")
        EXE = builds[0]
    unittest.main(verbosity=2)
