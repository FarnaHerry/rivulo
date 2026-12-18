"""Install the pinned aria2-next release. --update explicitly refreshes the pin."""
import argparse
import hashlib
import json
import platform
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "engines"
PINS = ROOT / "checksums.sha256"
REPO = "AnInsomniacy/aria2-next"


def latest():
    release = json.loads(subprocess.check_output([
        "gh", "release", "view", "-R", REPO, "--json", "tagName,assets"
    ]))
    tag = release["tagName"]
    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
        raise ValueError("unexpected release tag")
    assets = {a["name"]: a["digest"] for a in release["assets"]}
    checks = subprocess.check_output([
        "gh", "release", "download", tag, "-R", REPO,
        "-p", f"aria2-next-{tag[1:]}-checksums.sha256", "-O", "-"
    ]).decode("ascii")
    for line in checks.splitlines():
        digest, name = line.split()
        if not name.startswith("aria2-next-" + tag[1:] + "-") or assets.get(name) != "sha256:" + digest:
            raise ValueError("checksum disagrees with GitHub release metadata")
    return checks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update", action="store_true")
    checks = latest() if parser.parse_args().update else PINS.read_text("ascii")
    os_name = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}[platform.system()]
    machine = platform.machine().lower()
    if machine in ("aarch64", "arm64"):
        arch = "aarch64" if os_name == "linux" else "arm64"
    elif machine in ("x86_64", "amd64"):
        arch = "x86_64"
    else:
        raise SystemExit(f"Unsupported architecture: {machine}")
    ext = ".exe" if os_name == "windows" else ""
    suffix = f"-{os_name}-{arch}{ext}"
    [(digest, name)] = [line.split() for line in checks.splitlines() if line.endswith(suffix)]
    version = re.fullmatch(r"aria2-next-(\d+\.\d+\.\d+)" + re.escape(suffix), name)[1]
    dest = ROOT / ("aria2-next" + ext)

    def valid(path):
        return path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == digest

    if not valid(dest):
        with tempfile.NamedTemporaryFile(dir=ROOT, suffix=".part", delete=False) as tmp:
            path = Path(tmp.name)
        try:
            with path.open("wb") as out:
                subprocess.run(["gh", "release", "download", "v" + version, "-R", REPO,
                                "-p", name, "-O", "-"], stdout=out, check=True)
            if not valid(path):
                raise SystemExit("SHA256 mismatch, engine not installed")
            path.chmod(0o755)
            path.replace(dest)
        finally:
            path.unlink(missing_ok=True)
    if checks != PINS.read_text("ascii"):
        PINS.write_bytes(checks.encode("ascii"))
    print(f"{name}: SHA256 verified")


if __name__ == "__main__":
    main()
