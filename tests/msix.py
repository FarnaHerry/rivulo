"""Check the manifest or collect read-only, out-of-package evidence in a clean Windows VM."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

MSIX = Path(__file__).resolve().parents[1] / "packaging/msix"
HOST = "io.github.farnaherry.rivulo"
PRODUCTS = {"chrome": r"Google\Chrome", "edge": r"Microsoft\Edge", "chromium": "Chromium", "firefox": "Mozilla"}
KEYS = {name: rf"Software\{product}\NativeMessagingHosts\{HOST}" for name, product in PRODUCTS.items()}
DIRS = {"chromium": "NativeMessagingHosts", "firefox": "FirefoxNativeMessagingHosts"}
FAMILY = "farna.Rivulo_kghzxjve4eqxj"
V = "{http://schemas.microsoft.com/appx/manifest/virtualization/windows10}"
R = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities}"


def check_manifest(root):
    def exclusions(kind, container, item, expected):
        nodes = root.findall(f".//{{*}}{kind}WriteVirtualization")
        if len(nodes) != 1 or nodes[0].tag != V + kind + "WriteVirtualization":
            raise ValueError(f"Unexpected {kind} virtualization declaration")
        actual = nodes[0].findall(f"{V}{container}/{V}{item}")
        if sorted(node.text for node in actual) != sorted(expected):
            raise ValueError(f"Unexpected {item} scope")

    exclusions("Registry", "ExcludedKeys", "ExcludedKey", ["HKEY_CURRENT_USER\\" + key for key in KEYS.values()])
    if any(root.findall(f".//{{*}}{tag}") for tag in
           ("FileSystemWriteVirtualization", "FilesystemWriteVirtualization", "ExcludedDirectories", "ExcludedDirectory")):
        raise ValueError("MSIX host manifests belong in LocalState without file exclusions")
    restricted = {cap.get("Name") for cap in root.findall(f".//{R}Capability")}
    if restricted != {"runFullTrust", "unvirtualizedResources"}:
        raise ValueError("Unexpected restricted capabilities")
    if root.find(".//{*}TargetDeviceFamily").get("MinVersion") != "10.0.22000.0":
        raise ValueError("Unexpected minimum OS")
    if root.find(".//{*}ExecutionAlias").get("Alias") != "rivulo.exe":
        raise ValueError("Unexpected native host alias")
    print("PASS: Windows 11, four host keys, no file exclusions, rivulo.exe alias")


def check_dpi(root):
    settings = root.find("{urn:schemas-microsoft-com:asm.v3}application/"
                         "{urn:schemas-microsoft-com:asm.v3}windowsSettings")
    if (settings is None or
            settings.findtext("{http://schemas.microsoft.com/SMI/2005/WindowsSettings}dpiAware") != "true/pm" or
            settings.findtext("{http://schemas.microsoft.com/SMI/2016/WindowsSettings}dpiAwareness") != "PerMonitorV2"):
        raise ValueError("Missing per-monitor DPI settings")


def check_payload(archive):
    for logo, size in (("StoreLogo", 50), ("Square44x44Logo", 44), ("Square150x150Logo", 150)):
        image = archive.read(f"images/{logo}.png")
        if image[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack_from(">II", image, 16) != (size, size):
            raise ValueError(f"Unexpected dimensions for {logo}")
    sys.path.insert(0, str(MSIX.parents[1] / "scripts"))
    from package_msix import find_makeappx
    from package import check_windows_updater
    image = archive.read("rivulo.exe")
    check_windows_updater(image, store=True)
    if any("powershell.exe".encode(enc) in image.lower() for enc in ("ascii", "utf-16le")):
        raise ValueError("Windows installer helper found in Store executable")
    programs = sorted(name for name in archive.namelist() if name.lower().endswith(".exe"))
    if programs != ["engines/aria2-next.exe", "rivulo.exe"]:
        raise ValueError(f"Unexpected executables: {programs}")
    checksums = (MSIX.parents[1] / "engines/checksums.sha256").read_text("utf8")
    expected, = (line.split()[0] for line in checksums.splitlines() if line.endswith("-windows-x86_64.exe"))
    if hashlib.sha256(archive.read(programs[0])).hexdigest() != expected:
        raise ValueError("Unexpected engine hash")
    print("PASS: Store-managed updater, only Rivulo and pinned x64 engine executables")
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / "rivulo.exe"
        exe.write_bytes(image)
        manifest = Path(folder) / "embedded.xml"
        subprocess.run([find_makeappx().with_name("mt.exe"), "-nologo", f"-inputresource:{exe};#1",
                        f"-out:{manifest}"], check=True)
        check_dpi(ET.parse(manifest).getroot())
    print("PASS: 50/44/150 px icons and embedded PerMonitorV2 manifest")


def check_registration(expected, allow_empty=False, removed=False):
    import winreg

    local = Path(os.environ["LOCALAPPDATA"])
    state = local / "Packages" / FAMILY / "LocalState"
    files = {family: state / folder / (HOST + ".json") for family, folder in DIRS.items()}
    for folder in DIRS.values():
        if (local / "Rivulo" / folder).exists():
            raise ValueError(f"Legacy external folder exists: {folder}")
    if removed and ((state / "extension/manifest.json").exists() or (state / "extension-firefox/manifest.json").exists()):
        raise ValueError("Offline extension remains after uninstall")
    families = set()
    for browser, key in KEYS.items():
        family = "firefox" if browser == "firefox" else "chromium"
        try:
            handle = winreg.OpenKey(winreg.HKEY_CURRENT_USER, key)
        except FileNotFoundError:
            if browser in expected:
                raise ValueError(f"Missing {browser} registration")
            print(browser, "key absent")
            continue
        with handle:
            # First activation on Windows 11 can create the excluded leaf
            # before the user chooses a browser. Never silently accept this
            # in the strict post-uninstall check.
            if allow_empty and browser not in expected and winreg.QueryInfoKey(handle)[:2] == (0, 0):
                print(browser, "empty key, no registration")
                continue
            if browser not in expected or winreg.QueryValueEx(handle, "") != (str(files[family]), winreg.REG_SZ):
                raise ValueError(f"Unexpected {browser} registration")
            print(browser, "key matches")
            families.add(family)
    for family, file in files.items():
        if removed or family not in families:
            if not removed and allow_empty and file.parent.is_dir() and not any(file.parent.iterdir()):
                print(family, "empty directory, no manifest")
                continue
            if file.parent.exists():
                raise ValueError(f"{family} directory remains")
            print(family, "directory absent")
            continue
        doc = json.loads((MSIX / (family + ".json")).read_text("utf8"))
        doc["path"] = str(local / "Microsoft/WindowsApps/rivulo.exe")
        if json.loads(file.read_text("utf8")) != doc:
            raise ValueError(f"{family} manifest mismatch")
        print(family, "manifest matches")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path)
    parser.add_argument("--allow-empty", action="store_true",
                        help="Report empty MSIX placeholders separately during activation tests.")
    parser.add_argument("--removed", action="store_true",
                        help="Expect no LocalState host folders or offline extension, even for stale keys.")
    parser.add_argument("--expect", nargs="*", choices=PRODUCTS, help="Check HKCU and disk. No names means clean.")
    args = parser.parse_args()
    if args.removed and args.expect is None:
        parser.error("--removed requires --expect with the remaining registrations, if any")
    if args.package:
        with zipfile.ZipFile(args.package) as archive:
            check_manifest(ET.fromstring(archive.read("AppxManifest.xml")))
            check_payload(archive)
    else:
        check_manifest(ET.parse(MSIX / "AppxManifest.xml"))
        check_dpi(ET.parse(MSIX / "rivulo.exe.manifest").getroot())
    if args.expect is not None:
        check_registration(args.expect, args.allow_empty, args.removed)
