"""Sign the verified stable desktop packages in a freshly built Pages tree."""
import base64
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from publish_pages import BASE, ROOT, digest
from release_names import desktop_assets


FORMATS = [
    ("Windows 安装版", "windows", "x64", "windows_setup_exe"),
    ("macOS · Apple Silicon", "macos", "arm64", "macos_app_zip"),
    ("Linux AppImage", "linux", "x64", "linux_appimage"),
]


def sign_updates(site, key, public_key=ROOT / "packaging/update-key.txt"):
    # RFC 8410 SubjectPublicKeyInfo header followed by the 32-byte public key.
    expected = bytes.fromhex("302a300506032b6570032100") + base64.b64decode(public_key.read_text().strip(), validate=True)
    actual = subprocess.check_output(["openssl", "pkey", "-in", key, "-pubout", "-outform", "DER"])
    if actual != expected:
        raise ValueError("Update signing key does not match the desktop public key")
    folder, = (site / "downloads").iterdir()
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", folder.name):
        raise ValueError("Expected one stable download directory")
    version = folder.name[1:]
    packages = desktop_assets(version)
    checks = {name: sha for sha, name in (line.split() for line in (folder / "SHA256SUMS").read_text().splitlines())}
    assets = []
    with tempfile.TemporaryDirectory() as tmp:
        payload = Path(tmp) / "payload"
        for label, platform, arch, fmt in FORMATS:
            name = packages[label]
            path = folder / name
            if platform == "macos" and name not in checks and not path.exists():
                continue
            sha, size = digest(path), path.stat().st_size
            if sha != checks[name] or not size:
                raise ValueError(f"Unexpected update package: {name}")
            # Match DesktopUpdater::CanonicalSignaturePayload, including LF and no trailing newline.
            payload.write_bytes("\n".join(["huxerui-update-v1", version, platform, arch, fmt, sha, str(size)]).encode())
            signature = subprocess.check_output(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", payload])
            assets.append(dict(platform=platform, arch=arch, format=fmt, sha256=sha, size=size,
                               url=f"{BASE}/downloads/v{version}/{name}", key_id="rivulo-1",
                               ed25519_sig=base64.b64encode(signature).decode()))
    manifest = dict(schema_version=1, version=version, channel="stable", assets=assets)
    (site / "update-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    sign_updates(Path(sys.argv[1]), Path(sys.argv[2]))
