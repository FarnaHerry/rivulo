"""Run on the ordinary unsigned Windows build, without signing credentials."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import package
import sign_windows


class SigningTest(unittest.TestCase):
    def test_signing_scope(self):
        profiles = ROOT / "packaging/windows/signpath"
        ns = "{http://signpath.io/artifact-configuration/v1}"
        for stage, files in sign_windows.FILES.items():
            config = ET.parse(profiles / f"rivulo-{stage}.xml")
            entries = list(config.find(ns + "zip-file"))
            self.assertCountEqual([item.attrib["path"] for item in entries], files.keys())
            for item in entries:
                self.assertEqual([node.tag for node in item], [ns + "authenticode-sign"])
                self.assertNotIn("aria2", item.attrib["path"].lower())
                if stage != "msi":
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
