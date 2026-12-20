"""Check offline and store bundles and Pages using independent version numbers."""
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import package
import publish_pages as pages


class ExtensionReleaseTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.dist = self.root / "dist"
        self.dist.mkdir()
        source = self.root / "extension"
        shutil.copytree(ROOT / "extension", source)
        for name, version in [("manifest.json", "1.2.3"), ("manifest.firefox.json", "1.2.4")]:
            path = source / name
            doc = json.loads(path.read_bytes())
            doc["version"] = version
            path.write_text(json.dumps(doc), encoding="utf8")
        self.browser = "Rivulo-1.2.3-browser-extension.zip"
        self.firefox = "Rivulo-1.2.4-firefox-extension.zip"

    def bundle(self, desktop, store=False):
        with patch.object(package, "ROOT", self.root), patch.object(package, "VERSION", desktop):
            package.extensions(self.dist, store=store)
        return {p.name: pages.digest(p) for p in self.dist.glob("*.zip")}

    def test_desktop_only_upgrade(self):
        for store in (False, True):
            with self.subTest(store=store):
                first = self.bundle("2.0.0", store)
                self.assertEqual(set(first), {self.browser, self.firefox})
                os.utime(self.root / "extension/background.js", (946684800, 946684800))
                self.assertEqual(first, self.bundle("2.1.0", store))
                with zipfile.ZipFile(self.dist / self.browser) as z:
                    self.assertEqual("key" in json.loads(z.read("manifest.json")), not store)

    def test_download_page(self):
        version = "2.1.0"
        self.bundle(version)
        for name in [*pages.desktop_assets(version).values(), "aria2-next-3.1.5-source.tar.gz"]:
            (self.dist / name).touch()
        sums = "".join(f"{pages.digest(p)}  {p.name}\n" for p in self.dist.iterdir())
        (self.dist / "SHA256SUMS").write_text(sums)
        files = pages.verify(self.dist, version)
        pages.render_site(self.root, self.dist, files, version, "test")
        html = (self.root / "index.html").read_text("utf8")
        for name, label in [(self.browser, "Chrome / Edge / Chromium · v1.2.3"),
                            (self.firefox, "Firefox · v1.2.4")]:
            self.assertIn(f'downloads/v{version}/{name}', html)
            self.assertIn(label, html)
        self.assertIn(f"桌面稳定版 · v{version}", html)

    def test_reject_ambiguous_or_mislabeled_archives(self):
        names = self.bundle("2.1.0")
        wrong = self.browser.replace("1.2.3", "2.1.0")
        for candidates in ([self.firefox], [*names, wrong]):
            with self.assertRaises(ValueError):
                pages.extension_assets(self.dist, candidates)
        (self.dist / self.browser).rename(self.dist / wrong)
        with self.assertRaisesRegex(ValueError, "identity mismatch"):
            pages.extension_assets(self.dist, [wrong, self.firefox])


if __name__ == "__main__":
    unittest.main()
