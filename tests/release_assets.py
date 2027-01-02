"""Check the desktop-only release layout and backwards-compatible Pages builds."""
import json
import os
from contextlib import redirect_stdout
from io import StringIO
import re
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import package
import publish_pages as pages
import release_names as names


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
        self.write_checksums()
        files = pages.verify(self.dist, version)
        pages.render_site(self.site, self.dist, files, version, "test")
        return (self.site / "index.html").read_text("utf8")

    def write_checksums(self):
        sums = "".join(f"{pages.digest(p)}  {p.name}\n" for p in self.dist.iterdir() if p.name != "SHA256SUMS")
        (self.dist / "SHA256SUMS").write_text(sums)

    def test_020_download_names(self):
        html = self.bundle("0.1.20")
        expected = {
            "Rivulo-0.1.20-windows-x86_64.exe",
            "Rivulo-0.1.20-windows-x86_64.zip",
            "Rivulo-0.1.20-macos-arm64.zip",
            "Rivulo-0.1.20-linux-x86_64.deb",
            "Rivulo-0.1.20-linux-x86_64.rpm",
            "Rivulo-0.1.20-linux-x86_64.AppImage",
            "Rivulo-0.1.20-linux-x86_64.tar.gz",
        }
        self.assertEqual(set(names.desktop_assets("0.1.20").values()), expected)
        self.assertEqual(names.local_version(self.dist), "0.1.20")
        for page in [html, (self.site / "en.html").read_text("utf8")]:
            links = re.findall(r'<a class="file" href="downloads/v0\.1\.20/([^"]+)"', page)
            self.assertCountEqual(links, [*expected, "aria2-next-3.1.5-source.tar.gz"])
            self.assertIn("arm64", page)
            self.assertIn("x86_64", page)
        self.assertIn("Windows 安装版", html)
        self.assertIn("Windows 便携版", html)

    def test_version_boundary_and_local_detection(self):
        for v, deb in [("0.1.0", "rivulo_0.1.0_amd64.deb"), ("0.1.1", "rivulo_0.1.1_amd64.deb"),
                       ("0.1.2", "rivulo_0.1.2_x86_64.deb"), ("0.1.19", "rivulo_0.1.19_x86_64.deb")]:
            with self.subTest(version=v):
                (self.dist / deb).touch()
                self.assertEqual(names.local_version(self.dist), v)
                (self.dist / deb).unlink()
        old = names.desktop_assets("0.1.19")
        self.assertEqual(old["Windows 安装版"], "Rivulo-0.1.19-windows-x86_64-Setup.exe")
        self.assertEqual(old["Windows 便携版"], "Rivulo-0.1.19-windows-x86_64.zip")
        self.assertEqual(old["Fedora / RPM"], "rivulo-0.1.19-1.x86_64.rpm")
        self.assertEqual(names.filename("0.1.100", "setup"), "Rivulo-0.1.100-windows-x86_64.exe")
        (self.dist / "rivulo_0.1.20_x86_64.deb").touch()
        with self.assertRaises(ValueError):
            names.local_version(self.dist)
        (self.dist / "Rivulo-0.1.20-linux-x86_64.deb").touch()
        with self.assertRaises(ValueError):
            names.local_version(self.dist)

    def test_architecture_aliases(self):
        for alias in ("AMD64", "x64", "X64", "x86_64"):
            self.assertEqual(names.filename("0.1.20", "setup", alias), "Rivulo-0.1.20-windows-x86_64.exe")
        for alias in ("aarch64", "ARM64", "arm64"):
            self.assertEqual(names.filename("0.1.20", "deb", alias), "Rivulo-0.1.20-linux-arm64.deb")
        with self.assertRaises(ValueError):
            names.architecture("arm")
        with self.assertRaises(ValueError):
            names.filename("v0.1.20", "deb")

    def test_ci_distribution(self):
        for system, machine, suffixes in [
            ("windows", "AMD64", [".exe", ".zip"]),
            ("macos", "arm64", [".zip"]),
            ("linux", "x86_64", [".AppImage", ".tar.gz", ".deb", ".rpm"]),
        ]:
            folder = self.dist / system
            folder.mkdir()
            stem = names.bundle_name("0.1.20", system, machine)
            for suffix in suffixes:
                (folder / (stem + suffix)).touch()
            env = self.site / (system + ".env")
            with (
                patch.multiple(package, DIST=folder, VERSION="0.1.20", SYSTEM=system, ARCH=machine),
                patch.dict(os.environ, GITHUB_ACTIONS="true", GITHUB_ENV=str(env)),
                redirect_stdout(StringIO()),
            ):
                package.report_distribution()
            self.assertEqual(env.read_text().splitlines(), [f"RIVULO_BUNDLE={stem}"])
            extra = folder / (stem + "-extra.zip")
            extra.touch()
            with self.assertRaises(ValueError):
                names.check_distribution(folder, "0.1.20", system, machine)
            extra.unlink()
            (folder / (stem + suffixes[0])).unlink()
            with self.assertRaises(ValueError):
                names.check_distribution(folder, "0.1.20", system, machine)

    def test_reject_mixed_names_even_with_matching_checksums(self):
        self.bundle("0.1.20")
        for suffix in ["-Setup.exe", "-setup.exe", "-portable.zip"]:
            path = self.dist / ("Rivulo-0.1.20-windows-x86_64" + suffix)
            path.touch()
            self.write_checksums()
            with self.assertRaisesRegex(ValueError, "Unexpected release assets"):
                pages.verify(self.dist, "0.1.20")
            path.unlink()

    def test_independent_release(self):
        html = self.bundle("0.1.7")
        self.assertIn("https://github.com/FarnaHerry/rivulo-extension/releases", html)
        self.assertIn('href="https://addons.mozilla.org/firefox/addon/rivulo/"', html)
        self.assertIn('href="https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje"', html)
        self.assertNotIn("-extension.zip", html)
        self.assertIn("桌面稳定版 · v0.1.7", html)

    def test_english_downloads_and_support(self):
        zh = self.bundle("0.1.19")
        en = (self.site / "en.html").read_text("utf8")
        self.assertIn('href="en.html"', zh)
        self.assertIn('href="support.html"', en)
        self.assertIn('href="https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje"', en)
        self.assertIn("Windows portable", en)
        self.assertIn("Stable desktop release · v0.1.19", en)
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
