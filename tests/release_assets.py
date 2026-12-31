"""Check the desktop-only release layout and backwards-compatible Pages builds."""
import json
import re
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import publish_pages as pages


class ReleaseAssetsTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.site = Path(tmp.name)
        self.dist = self.site / "dist"
        self.dist.mkdir()

    def bundle(self, version, browsers=(), skip_macos=False):
        macos_name = pages.desktop_assets(version)["macOS · Apple Silicon"]
        for name in [*pages.desktop_assets(version).values(), "aria2-next-3.1.5-source.tar.gz"]:
            if skip_macos and name == macos_name:
                continue
            (self.dist / name).touch()
        for kind in browsers:
            manifest = {"version": "0.1.6"}
            if kind == "firefox":
                manifest["browser_specific_settings"] = {"gecko": {}}
            with zipfile.ZipFile(self.dist / f"Rivulo-0.1.6-{kind}-extension.zip", "w") as z:
                z.writestr("manifest.json", json.dumps(manifest))
        sums = "".join(f"{pages.digest(p)}  {p.name}\n" for p in self.dist.iterdir())
        (self.dist / "SHA256SUMS").write_text(sums)
        files = pages.verify(self.dist, version)
        pages.render_site(self.site, self.dist, files, version, "test")
        return (self.site / "index.html").read_text("utf8")

    def test_independent_release(self):
        html = self.bundle("0.1.7")
        self.assertIn("https://github.com/FarnaHerry/rivulo-extension/releases", html)
        self.assertIn('href="https://addons.mozilla.org/firefox/addon/rivulo/"', html)
        self.assertIn('href="https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje"', html)
        self.assertNotIn("-extension.zip", html)
        self.assertIn("桌面稳定版 · v0.1.7", html)

    def test_english_downloads_and_support(self):
        zh = self.bundle("0.1.18")
        en = (self.site / "en.html").read_text("utf8")
        self.assertIn('href="en.html"', zh)
        self.assertIn('href="support.html"', en)
        self.assertIn('href="https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje"', en)
        self.assertIn("Windows portable", en)
        self.assertIn("Stable desktop release · v0.1.18", en)
        self.assertNotRegex(en, r"@[A-Z_]+@|<span>[^<]*[\u4e00-\u9fff]")
        downloads = r'<a class="file" href="([^"]+)"'
        self.assertEqual(re.findall(downloads, zh), re.findall(downloads, en))
        support = (self.site / "support.html").read_text("utf8")
        self.assertIn('href="https://github.com/FarnaHerry/rivulo/issues"', support)
        self.assertIn('id="zh"', support)
        for asset in ["site.css", "copy.js", "privacy.html"]:
            self.assertTrue((self.site / asset).is_file())

    def test_legacy_release(self):
        html = self.bundle("0.1.5", ["browser", "firefox"])
        for kind in ("browser", "firefox"):
            self.assertIn(f"downloads/v0.1.5/Rivulo-0.1.6-{kind}-extension.zip", html)

    def test_legacy_requires_both_archives(self):
        with self.assertRaisesRegex(ValueError, "firefox"):
            self.bundle("0.1.6", ["browser"])

    def test_reject_extension_in_new_desktop_release(self):
        with self.assertRaisesRegex(ValueError, "rivulo-extension"):
            self.bundle("0.1.7", ["browser", "firefox"])

    def test_optional_macos_release(self):
        html = self.bundle("0.1.10", skip_macos=True)
        self.assertIn("Rivulo-0.1.10-windows-x86_64-Setup.exe", html)
        self.assertNotIn("macos-arm64.zip", html)


if __name__ == "__main__":
    unittest.main()
