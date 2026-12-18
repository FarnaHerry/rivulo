"""Integration probe for a built Rivulo and its pinned engine. No external HTTP."""
import hashlib
import json
import queue
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = hashlib.shake_256(b"rivulo").digest(8 * 1024 * 1024)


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

    def until(self, **fields):
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            event = self.events.get(timeout=20)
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
        result = send("chrome-extension://" + "a" * 32 + "/",
                      data=len(data).to_bytes(4, sys.byteorder) + data)
        self.assertEqual(int.from_bytes(result[:4], sys.byteorder), len(result) - 4)
        self.assertTrue(json.loads(result[4:])["queued"])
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
        self.assertEqual(replies[1]["result"]["tools"][0]["name"], "propose_download")
        self.assertIn("error", replies[3])
        self.assertCountEqual([p.read_text() for p in (root / "inbox").glob("*.url")],
                              [self.base + "/" + name for name in ("cli", "browser", "mcp")])
        self.assertEqual(self.requests, [])
        self.assertFalse((root / "rivulo.db").exists())

    def test_download(self):
        output = self.invoke("/file")
        self.assertIn(f"complete {len(DATA)}/{len(DATA)}", output)
        self.verify_file()

    def test_background_queue(self):
        second = self.dest.with_name("second.bin")
        with QueueClient(self.dest.parent / "state") as client:
            client.send("add", url=self.base + "/slow", path=str(self.dest))
            client.send("add", url=self.base + "/slow", path=str(second))
            client.until(id=1, status="downloading")
            client.until(id=2, status="downloading")
            client.send("pause", id=1)
            client.until(id=1, status="paused")
            client.until(id=2, status="complete")
            client.send("forget", id=2)
            client.until(forgotten=2)
            client.send("resume", id=1)
            client.until(id=1, status="complete")
        self.verify_file()
        self.assertEqual(second.read_bytes(), DATA)

    def test_pause_resume(self):
        output = self.invoke("/slow", "pause")
        self.assertRegex(output, r"(?s)downloading [1-9]\d*/.*paused .*complete ")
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

    def test_missing(self):
        self.assertIn("failed ", self.invoke("/missing", ok=False))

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
            client.send("add", url=str(torrent), path=str(self.dest), options={"seed-time": "0"})
            client.until(id=1, status="complete")
        self.assertEqual(self.dest.with_name("seed.bin").read_bytes(), DATA)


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
