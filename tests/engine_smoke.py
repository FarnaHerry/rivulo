"""Integration probe for a built Rivulo and its pinned engine. No external HTTP."""
import hashlib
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
        if self.path == "/missing":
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
        try:
            for pos in range(start, end + 1, 32768):
                self.wfile.write(DATA[pos:min(pos + 32768, end + 1)])
                if self.path == "/slow":
                    time.sleep(0.025)
        except (ConnectionError, TimeoutError):
            pass  # The engine closes the original connection on pause/cancel.


class EngineTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="rivulo test ")
        self.addCleanup(tmp.cleanup)
        self.dest = Path(tmp.name) / "下载 文件.bin"
        server = ThreadingHTTPServer(("127.0.0.1", 0), Source)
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

    def test_download(self):
        output = self.invoke("/file")
        self.assertIn(f"complete {len(DATA)}/{len(DATA)}", output)
        self.verify_file()

    def test_pause_resume(self):
        output = self.invoke("/slow", "pause")
        self.assertRegex(output, r"(?s)downloading [1-9]\d*/.*paused .*complete ")
        self.verify_file()

    def test_cancel(self):
        self.assertIn("removed ", self.invoke("/slow", "cancel"))
        self.assertTrue(self.dest.exists())

    def test_remove_keeps_file(self):
        self.invoke("/file", "remove")
        self.verify_file()

    def test_missing(self):
        self.assertIn("failed ", self.invoke("/missing", ok=False))

    def test_existing_file(self):
        self.dest.write_bytes(b"keep")
        self.assertIn("new output file", self.invoke("/file", ok=False))
        self.assertEqual(self.dest.read_bytes(), b"keep")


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
