"""Build the Rivulo download site from verified GitHub Release assets on Linux."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile
from email.utils import formatdate

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://farnaherry.github.io/rivulo"
REPO = "FarnaHerry/rivulo"
KEY = ROOT / "packaging/rivulo.asc"
# One verified archive per engine version, shared by all releases of Rivulo using it.
ENGINE_SOURCES = {
    "3.1.5": ("v0.1.2", "3567107dad38e85a2effcd80b79dfbd2683eee017a027537c6eb5413d99cdfb4"),
}


def run(*args, cwd=None):
    return subprocess.check_output(args, text=True, cwd=cwd).strip()


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def fingerprint(key):
    data = run("gpg", "--batch", "--with-colons", "--show-keys", key)
    return next(line.split(":")[9] for line in data.splitlines() if line.startswith("fpr:"))


def assets(version):
    prefix = f"Rivulo-{version}-"
    deb_arch = "amd64" if version in ("0.1.0", "0.1.1") else "x86_64"
    return {
        "Windows 安装版": prefix + "windows-x86_64-Setup.exe",
        "Windows 便携版": prefix + "windows-x86_64.zip",
        "macOS · Apple Silicon": prefix + "macos-arm64.zip",
        "Ubuntu / Debian": f"rivulo_{version}_{deb_arch}.deb",
        "Fedora / RPM": f"rivulo-{version}-1.x86_64.rpm",
        "Linux AppImage": prefix + "linux-x86_64.AppImage",
        "Linux 压缩包": prefix + "linux-x86_64.tar.gz",
        "Chrome / Edge / Chromium": prefix + "browser-extension.zip",
        "Firefox": prefix + "firefox-extension.zip",
    }


def download(tag, dest, legacy=False):
    release = json.loads(run("gh", "api", f"repos/{REPO}/releases/{tag}"))
    ref = release["tag_name"]
    if release["draft"] or release["prerelease"] or not re.fullmatch(r"v\d+\.\d+\.\d+", ref):
        raise ValueError("Expected a stable release")
    dest.mkdir(parents=True, exist_ok=True)
    for item in release["assets"]:
        name = item["name"]
        if legacy and not name.endswith((".deb", ".rpm")):
            continue
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*", name):
            raise ValueError(name)
        run("gh", "release", "download", ref, "--repo", REPO, "--pattern", name, "--dir", dest)
        if "sha256:" + digest(dest / name) != item["digest"]:
            raise ValueError(f"GitHub digest mismatch for {name}")
    return ref[1:]


def verify(folder, version):
    packages = assets(version)
    checks = {}
    for line in (folder / "SHA256SUMS").read_text().splitlines():
        sha, name = line.split()
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*", name) or digest(folder / name) != sha:
            raise ValueError(f"Invalid release checksum for {name}")
        checks[name] = sha
    if not set(packages.values()) <= checks.keys() or set(checks) != {p.name for p in folder.iterdir()} - {"SHA256SUMS"}:
        raise ValueError("Incomplete release")
    return packages


def engine_source(site, public, portable):
    # Read the released engine identity, even if main already pins a newer version.
    with zipfile.ZipFile(portable) as bundle:
        pins = bundle.read("Rivulo/licenses/engine.sha256").decode().splitlines()
        sha, binary = next(line.split() for line in pins if line.endswith("-windows-x86_64.exe"))
        if hashlib.sha256(bundle.read("Rivulo/engines/aria2-next.exe")).hexdigest() != sha:
            raise ValueError("Bundled engine does not match its checksum")
    version = re.fullmatch(r"aria2-next-(\d+\.\d+\.\d+)-windows-x86_64\.exe", binary)[1]
    tag, expected = ENGINE_SOURCES[version]
    name = f"aria2-next-{version}-source.tar.gz"
    target = site / "downloads" / tag / name
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        if (public / name).is_file():
            shutil.copyfile(public / name, target)
        else:
            run("gh", "release", "download", tag, "--repo", REPO, "--pattern", name, "--dir", target.parent)
    if digest(target) != expected:
        raise ValueError("Engine source checksum mismatch")
    return f'<a href="{target.relative_to(site).as_posix()}" download>aria2-next {version} 源码（GPLv2）</a>'


def sign(path, key, output, clear=False):
    run("gpg", "--batch", "--yes", "--local-user", key, "--digest-algo", "SHA256",
        "--output", output, "--armor", "--clearsign" if clear else "--detach-sign", path)
    run("gpg", "--batch", "--verify", output, *([] if clear else [path]))


def apt_repo(deb, root, key, version):
    # APT and dpkg require Debian architecture names regardless of the download filename.
    if run("dpkg-deb", "-f", deb, "Package") != "rivulo" or run("dpkg-deb", "-f", deb, "Version") != version or \
            run("dpkg-deb", "-f", deb, "Architecture") != "amd64":
        raise ValueError("DEB identity mismatch")
    pool = root / "pool/main/r/rivulo"
    stable = root / "dists/stable"
    index = stable / "main/binary-amd64"
    pool.mkdir(parents=True)
    index.mkdir(parents=True)
    shutil.copyfile(deb, pool / deb.name)
    data = (run("dpkg-deb", "-f", deb) + "\n" +
            f"Filename: {(pool / deb.name).relative_to(root)}\nSize: {deb.stat().st_size}\nSHA256: {digest(deb)}\n\n").encode()
    (index / "Packages").write_bytes(data)
    (index / "Packages.gz").write_bytes(gzip.compress(data, mtime=0))
    release = stable / "Release"
    release.write_text("Origin: Rivulo\nLabel: Rivulo\nSuite: stable\nCodename: stable\n"
                       f"Date: {formatdate(usegmt=True)}\nArchitectures: amd64\nComponents: main\nSHA256:\n" +
                       "".join(f" {digest(p)} {p.stat().st_size} {p.relative_to(stable)}\n" for p in sorted(index.iterdir())))
    sign(release, key, stable / "InRelease", clear=True)
    sign(release, key, stable / "Release.gpg")


def rpm_repo(package, root, key, version):
    if run("rpm", "-qp", "--qf", "%{NAME} %{VERSION} %{ARCH}", package) != f"rivulo {version} x86_64":
        raise ValueError("RPM identity mismatch")
    root.mkdir(parents=True)
    target = root / package.name
    shutil.copyfile(package, target)
    run("rpmsign", "--define", f"_gpg_name {key}", "--define", f"_openpgp_sign_id {key}",
        "--define", "__gpg /usr/bin/gpg", "--define", "_gpg_digest_algo sha256", "--addsign", target)
    with tempfile.TemporaryDirectory() as db:
        run("rpm", "--dbpath", db, "--import", KEY)
        result = run("rpmkeys", "--dbpath", db, "--checksig", "--verbose", target)
        if "signature" not in result.lower() or digest(target) == digest(package):
            raise ValueError("Missing RPM signature")
    run("createrepo_c", "--checksum", "sha256", root)
    metadata = root / "repodata/repomd.xml"
    sign(metadata, key, metadata.with_suffix(".xml.asc"))


def build(site, folder, version, legacy):
    files = verify(folder, version)
    key = fingerprint(KEY)
    if not re.fullmatch(r"[0-9A-F]{40}", key):
        raise ValueError("Invalid key")
    site.mkdir(parents=True, exist_ok=True)
    if any(site.iterdir()):
        raise ValueError("Use an empty output directory")
    shutil.copyfile(KEY, site / "rivulo.asc")
    shutil.copyfile(ROOT / "extension/icon128.png", site / "rivulo.png")
    public = site / "downloads" / ("v" + version)
    shutil.copytree(folder, public)
    source_link = engine_source(site, public, public / files["Windows 便携版"])
    sign(public / "SHA256SUMS", key, public / "SHA256SUMS.asc")
    deb, rpm = public / files["Ubuntu / Debian"], public / files["Fedora / RPM"]
    apt_repo(deb, site / "apt", key, version)
    rpm_repo(rpm, site / "rpm/x86_64", key, version)
    for package in [*legacy, deb, rpm]:
        shutil.copyfile(package, site / package.name)
    native = sorted(p for p in site.iterdir() if p.suffix in (".deb", ".rpm"))
    (site / "SHA256SUMS").write_text("".join(f"{digest(p)}  {p.name}\n" for p in native))
    sign(site / "SHA256SUMS", key, site / "SHA256SUMS.asc")
    cards = []
    for label, name in files.items():
        ext = "tar.gz" if name.endswith(".tar.gz") else name.rsplit(".", 1)[1]
        mb = (public / name).stat().st_size / 1048576
        size = f"{mb:.1f} MB" if mb >= 1 else f"{mb*1024:.0f} KB"
        cards.append(f'<a class="file" href="downloads/v{version}/{name}" download>'
                     f'<span>{label}</span><small>{ext.upper()} · {size}</small></a>')
    for name in ["index.html", "privacy.html", "setup-repo.sh", "rivulo.repo"]:
        text = (ROOT / "website" / name).read_text()
        text = text.replace("@RPM_CONFIG@", (ROOT / "website/rivulo.repo").read_text().strip())
        for token, value in {"@BASE@": BASE, "@KEY@": key, "@VERSION@": version,
                             "@ENGINE_SOURCE@": source_link, "@CARDS@": "\n".join(cards)}.items():
            text = text.replace(token, value)
        (site / name).write_text(text)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--local", type=Path, help="Use a verified local release folder instead of GitHub")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        source = args.local or Path(tmp) / "latest"
        old = Path(tmp) / "legacy"
        if args.local:
            package, = source.glob("rivulo_*.deb")
            version = package.name.split("_")[1]
        else:
            version = download("latest", source)
            for tag in ["v0.1.0", "v0.1.1"]:
                if tag != "v" + version:
                    download("tags/" + tag, old, legacy=True)
        build(args.output.resolve(), source.resolve(), version, old.glob("*"))
