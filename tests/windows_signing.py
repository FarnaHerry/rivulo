"""Run on the ordinary unsigned Windows build, without signing credentials."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import uuid
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import package
import sign_windows


class SigningTest(unittest.TestCase):
    def test_windows_release_layouts(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(package, "ROOT", Path(tmp)):
            def build(folder, *, profile="release", status="ok", arch=package.ARCH):
                output = Path(tmp) / "target" / folder
                (output / "bin").mkdir(parents=True)
                exe = output / "bin/rivulo.exe"
                exe.touch()
                config = {"profile": profile, "triple": f"{arch}-pc-windows-msvc"}
                result = {"data": {"configuration": config, "status": status}}
                (output / "result.json").write_text(json.dumps(result), encoding="utf8")
                return exe.resolve()

            build(".build/dev", profile="dev")
            build(".build/failed", status="failed")
            build(".build/other", arch="i686")
            with self.assertRaises(SystemExit):
                package.windows_release()
            legacy = build(f"{package.ARCH}-windows-msvc/legacy")
            self.assertEqual(package.windows_release(), legacy)
            current = build(".build/current")
            with self.assertRaises(SystemExit):
                package.windows_release()
            legacy.unlink()
            self.assertEqual(package.windows_release(), current)

    def test_installer_preflight(self):
        shell = package.SETUP_BUILD / "shell"
        ns = {"w": "http://wixtoolset.org/schemas/v4/wxs"}
        bundle = ET.parse(shell / "Bundle.wxs")
        msi = ET.parse(shell / "Package.wxs")
        for document, element, kind in [(bundle, "Bundle", "bundle"), (msi, "Package", "msi")]:
            expected = uuid.uuid5(uuid.NAMESPACE_DNS, f"{package.APP_ID}.{kind}")
            product = document.find(f"w:{element}", ns)
            self.assertEqual(product.get("Name"), "Rivulo")
            self.assertEqual(product.get("Manufacturer"), "Rivulo")
            self.assertEqual(uuid.UUID(product.get("UpgradeCode")), expected)
        for value in msi.findall(".//w:RegistryValue", ns):
            self.assertEqual(value.get("Key"), rf"Software\{package.APP_ID}\Rivulo")
        variables = {v.get("Name"): v.get("Value") for v in bundle.findall(".//w:Variable", ns)}
        self.assertEqual(variables["HuxerUIMsiUpgradeCode"], msi.find("w:Package", ns).get("UpgradeCode"))
        self.assertEqual(variables["HuxerUIApplications"], rf"{package.PROGRAM};engines\{package.ENGINE}")
        self.assertEqual(variables["HuxerUIAppClosePolicy"], "close")
        self.assertEqual(variables["CreateDesktopShortcut"], "0")
        self.assertEqual((shell / "app.ico").read_bytes(), (ROOT / "assets/rivulo.ico").read_bytes())
        self.assertIsNotNone(msi.find("w:Package/w:MajorUpgrade", ns))
        shortcut = msi.find("w:Package/w:Feature[@Id='DesktopShortcut']/w:Level", ns)
        self.assertEqual(shortcut.get("Condition"), "CREATE_DESKTOP_SHORTCUT = 1")
        location = msi.find(".//w:SetProperty[@Id='ARPINSTALLLOCATION']", ns)
        self.assertEqual(location.get("Value"), "[INSTALLFOLDER]")
        properties = {p.get("Name"): p.get("Value") for p in bundle.findall(".//w:MsiProperty", ns)}
        self.assertEqual(properties["MSIRESTARTMANAGERCONTROL"], "Disable")
        self.assertEqual(properties["INSTALLFOLDER"], "[InstallFolder]")
        self.assertEqual(properties["CREATE_DESKTOP_SHORTCUT"], "[CreateDesktopShortcut]")

    def test_installer_resources(self):
        catalogs = package.SETUP_BUILD / "shell/installer-resources"
        for locale in ("strings", "strings-zh"):
            with self.subTest(locale=locale):
                folder = catalogs / locale
                messages = (folder / "common.properties").read_text("utf8")
                self.assertNotIn("@PROJECT_NAME@", messages)
                self.assertIn("Rivulo", messages)
                for key in ("repair", "uninstall", "show_log", "copy_details", "force_close_warning"):
                    self.assertRegex(messages, rf"(?m)^{key} = \S")
                hint = (folder / "rivulo.properties").read_text("utf8")
                self.assertRegex(hint, r"(?m)^tray_hint = .*Rivulo")

    def test_signing_scope(self):
        stem = f"Rivulo-{package.VERSION}-windows-x86_64"
        self.assertEqual(sign_windows.FILES["setup"], {"rivulo-Setup.exe": stem + ".exe"})
        for suffix in (".exe", ".zip"):
            self.assertTrue((package.DIST / (stem + suffix)).is_file())
        profiles = ROOT / "packaging/windows/signpath"
        ns = "{http://signpath.io/artifact-configuration/v1}"
        for stage, files in sign_windows.FILES.items():
            config = ET.parse(profiles / f"rivulo-{stage}.xml")
            entries = list(config.find(ns + "zip-file"))
            self.assertCountEqual([item.attrib["path"] for item in entries], files.keys())
            for item in entries:
                self.assertEqual([node.tag for node in item], [ns + "authenticode-sign"])
                self.assertNotIn("aria2", item.attrib["path"].lower())
                if stage == "msi":
                    self.assertEqual(item.attrib["author"], "Rivulo")
                else:
                    self.assertEqual(item.attrib["product-name"].lower(), "rivulo")
                    self.assertEqual(item.attrib["product-version"], "${version}")

    def test_burn_roundtrip(self):
        setup = package.DIST / package.SETUP_NAME
        plan = json.loads((package.SETUP_BUILD / "Release/installer.json").read_text("utf8"))
        with tempfile.TemporaryDirectory() as folder:
            engine = Path(folder) / "engine.exe"
            output = Path(folder) / "setup.exe"
            package.run(plan["wix"], "burn", "detach", setup, "-engine", engine)
            package.run(plan["wix"], "burn", "reattach", setup, "-engine", engine, "-o", output)
            self.assertEqual(package.digest(output), package.digest(setup))
            for path in (engine, output):
                result = subprocess.run(["pwsh", "-NoProfile", "-File", ROOT / "scripts/verify_windows.ps1",
                                         path, package.VERSION], capture_output=True, timeout=60)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(b"NotSigned", result.stderr)


if __name__ == "__main__":
    unittest.main()
