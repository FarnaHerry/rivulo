"""Build an unsigned x64 Store MSIX from a release build. Microsoft signs it after certification.

Local sideload testing still requires signing a test copy with a matching Publisher certificate.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_NAME = "farna.Rivulo"
DEFAULT_PUBLISHER = "CN=37AE62F6-16B0-48A9-B761-44235571070D"
DEFAULT_PUBLISHER_DISPLAY = "farna"


def load_release_packager():
    spec = importlib.util.spec_from_file_location("release_packager", ROOT / "scripts/package.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def find_makeappx():
    base = Path(r"C:\Program Files (x86)\Windows Kits\10\bin")
    candidates = []
    for folder in base.glob("10.*") if base.is_dir() else []:
        exe = folder / "x64/makeappx.exe"
        if exe.is_file() and tuple(map(int, folder.name.split(".")[1:])) >= (0, 22000, 0):
            candidates.append((tuple(map(int, folder.name.split(".")[1:])), exe))
    if candidates:
        return max(candidates, key=lambda item: item[0])[1]
    if tool := shutil.which("makeappx.exe"):
        return Path(tool)
    raise SystemExit("makeappx.exe not found; install the Windows 11 SDK")


def store_version(version):
    parts = version.split(".")
    if not (2 <= len(parts) <= 4) or not all(p.isdigit() for p in parts):
        raise ValueError(f"Unexpected package version: {version}")
    while len(parts) < 4:
        parts.append("0")
    if int(parts[3]) != 0:
        raise ValueError(f"Store MSIX version must end in .0: {version}")
    return ".".join(parts)


def make_icons(folder):
    icons = {"StoreLogo.png": 50, "Square44x44Logo.png": 44, "Square150x150Logo.png": 150}
    folder.mkdir(parents=True, exist_ok=True)
    sharp = ROOT / "target/brand/node_modules/sharp"
    node = shutil.which("node")
    if node and sharp.is_dir():
        script = (
            f"const sharp = require({json.dumps(str(sharp))});"
            "const fs = require('node:fs'), path = require('node:path');"
            f"const src = {json.dumps(str(ROOT / 'assets/rivulo.png'))};"
            f"const out = {json.dumps(str(folder))};"
            f"const sizes = {json.dumps(icons)};"
            "Promise.all(Object.entries(sizes).map(([name, size]) =>"
            " sharp(src).resize(size, size).png().toFile(path.join(out, name)))).catch(e => { console.error(e); process.exit(1); });"
        )
        subprocess.run([node, "-e", script], check=True)
        return
    raise SystemExit("Install Node.js and run npm install --prefix target/brand sharp@0.34.5")


def embed_dpi_manifest(makeappx, executable):
    # Change only the unsigned staging copy, never the shared release binary.
    mt = makeappx.with_name("mt.exe")
    if not mt.is_file():
        raise SystemExit("Install the Windows 11 SDK including mt.exe next to makeappx.exe")
    subprocess.run([mt, "-nologo", "-manifest", ROOT / "packaging/msix/rivulo.exe.manifest",
                    f"-outputresource:{executable};#1"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", default=DEFAULT_NAME)
    parser.add_argument("--publisher", default=DEFAULT_PUBLISHER)
    parser.add_argument("--publisher-display", default=DEFAULT_PUBLISHER_DISPLAY)
    parser.add_argument("--out", type=Path, default=ROOT / "target/dist-msix")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9.]{1,50}", args.name) or not args.publisher.startswith("CN="):
        raise SystemExit("Invalid MSIX identity name or publisher")

    pkg = load_release_packager()
    if not pkg.WINDOWS or pkg.ARCH != "x86_64":
        raise SystemExit("The Store package requires an x64 Windows build")
    if not (pkg.EXTENSION / "manifest.json").is_file():
        raise SystemExit("Run git submodule update --init vendor/rivulo-extension before packaging")
    args.out.mkdir(parents=True, exist_ok=True)
    archive = args.out / f"Rivulo-{pkg.VERSION}-windows-x86_64.msix"

    with tempfile.TemporaryDirectory(prefix="rivulo-msix-") as tmp:
        payload = Path(tmp) / "payload"
        pkg.stage(payload, store=True)
        for extra in payload.glob("rivulo.msi-install"):
            extra.unlink()
        template = (ROOT / "packaging/msix/AppxManifest.xml").read_text(encoding="utf-8")
        manifest = (template
                    .replace("@IDENTITY_NAME@", args.name)
                    .replace("@IDENTITY_PUBLISHER@", args.publisher)
                    .replace("@PUBLISHER_DISPLAY_NAME@", args.publisher_display)
                    .replace("@VERSION@", store_version(pkg.VERSION)))
        (payload / "AppxManifest.xml").write_text(manifest, encoding="utf-8", newline="\n")
        make_icons(payload / "images")
        makeappx = find_makeappx()
        embed_dpi_manifest(makeappx, payload / "rivulo.exe")
        subprocess.run([makeappx, "pack", "/d", payload, "/p", archive, "/o"], check=True)

    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        assert "AppxManifest.xml" in z.namelist()
        assert "rivulo.exe" in z.namelist()
        assert "engines/aria2-next.exe" in z.namelist()
        assert "extension/manifest.json" in z.namelist()
    print(pkg.digest(archive), archive)


if __name__ == "__main__":
    main()
