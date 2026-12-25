"""Exercise the desktop feed with ephemeral keys and local packages."""
import base64
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from publish_pages import BASE, desktop_assets, digest
from sign_updates import sign_updates


class UpdateFeed(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.site = Path(temp.name)
        self.folder = self.site / "downloads/v1.2.3"
        self.folder.mkdir(parents=True)
        self.key = self.site / "private.pem"
        self.public = self.site / "public.der"
        self.pin = self.site / "key.txt"
        subprocess.run(["openssl", "genpkey", "-algorithm", "ED25519", "-out", self.key], check=True)
        subprocess.run(["openssl", "pkey", "-in", self.key, "-pubout", "-outform", "DER", "-out", self.public], check=True)
        self.pin.write_bytes(base64.b64encode(self.public.read_bytes()[-32:]))
        checks = []
        for name in desktop_assets("1.2.3").values():
            file = self.folder / name
            file.write_bytes(name.encode())
            checks.append(f"{digest(file)}  {name}")
        (self.folder / "SHA256SUMS").write_text("\n".join(checks))
        self.manifest = self.site / "update-manifest.json"

    def test_native_packages(self):
        sign_updates(self.site, self.key, self.pin)
        feed = json.loads(self.manifest.read_bytes())
        self.assertEqual((feed["version"], feed["channel"], feed["schema_version"]), ("1.2.3", "stable", 1))
        expected = {("windows", "x64"): ("windows_setup_exe", "windows-x86_64-Setup.exe"),
                    ("macos", "arm64"): ("macos_app_zip", "macos-arm64.zip"),
                    ("linux", "x64"): ("linux_appimage", "linux-x86_64.AppImage")}
        payload = self.site / "payload"
        signature = self.site / "signature"
        for asset in feed["assets"]:
            os, arch = asset["platform"], asset["arch"]
            fmt, suffix = expected.pop((os, arch))
            file = self.folder / f"Rivulo-1.2.3-{suffix}"
            self.assertEqual(asset["url"], f"{BASE}/downloads/v1.2.3/{file.name}")
            self.assertEqual((asset["format"], asset["sha256"], asset["size"]), (fmt, digest(file), file.stat().st_size))
            payload.write_bytes((f"huxerui-update-v1\n1.2.3\n{os}\n{arch}\n{fmt}\n"
                                 f"{digest(file)}\n{file.stat().st_size}").encode())
            signature.write_bytes(base64.b64decode(asset["ed25519_sig"], validate=True))
            subprocess.run(["openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                            "-inkey", self.public, "-in", payload, "-sigfile", signature], check=True)
        self.assertFalse(expected)

    def test_optional_macos_package(self):
        macos = self.folder / desktop_assets("1.2.3")["macOS · Apple Silicon"]
        macos.unlink()
        checks = [f"{digest(p)}  {p.name}" for p in self.folder.iterdir() if p.name != "SHA256SUMS"]
        (self.folder / "SHA256SUMS").write_text("\n".join(checks))
        sign_updates(self.site, self.key, self.pin)
        feed = json.loads(self.manifest.read_bytes())
        platforms = {(a["platform"], a["arch"]) for a in feed["assets"]}
        self.assertEqual(platforms, {("windows", "x64"), ("linux", "x64")})

    def test_reject_mismatched_key_and_changed_package(self):
        wrong = self.site / "wrong.txt"
        wrong.write_bytes(base64.b64encode(bytes(32)))
        with self.assertRaises(ValueError):
            sign_updates(self.site, self.key, wrong)
        next(self.folder.glob("*.exe")).write_bytes(b"changed")
        with self.assertRaises(ValueError):
            sign_updates(self.site, self.key, self.pin)
        self.assertFalse(self.manifest.exists())


if __name__ == "__main__":
    unittest.main()
