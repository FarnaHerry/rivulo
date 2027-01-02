"""Public desktop filenames. Package metadata and updater protocol IDs are independent."""
import re

STANDARD_NAMES_FROM = (0, 1, 20)

# kind: (download label, OS, published architecture, filename suffix)
PACKAGES = {
    "setup": ("Windows 安装版", "windows", "x86_64", ".exe"),
    "portable": ("Windows 便携版", "windows", "x86_64", ".zip"),
    "macos": ("macOS · Apple Silicon", "macos", "arm64", ".zip"),
    "deb": ("Ubuntu / Debian", "linux", "x86_64", ".deb"),
    "rpm": ("Fedora / RPM", "linux", "x86_64", ".rpm"),
    "appimage": ("Linux AppImage", "linux", "x86_64", ".AppImage"),
    "tar": ("Linux 压缩包", "linux", "x86_64", ".tar.gz"),
}


def architecture(machine):
    name = machine.lower()
    if name in ("amd64", "x64", "x86_64"):
        return "x86_64"
    if name in ("aarch64", "arm64"):
        return "arm64"
    raise ValueError(f"Unsupported architecture: {machine}")


def version_tuple(version):
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError(f"Expected a numeric release version: {version}")
    return tuple(map(int, version.split(".")))


def bundle_name(version, system, machine):
    version_tuple(version)
    if system not in {"windows", "macos", "linux"}:
        raise ValueError(f"Unsupported system: {system}")
    return f"Rivulo-{version}-{system}-{architecture(machine)}"


def filename(version, kind, machine=None):
    _, system, default_arch, suffix = PACKAGES[kind]
    v = version_tuple(version)
    if v < STANDARD_NAMES_FROM:
        if kind == "deb":
            deb_arch = "amd64" if v <= (0, 1, 1) else "x86_64"
            return f"rivulo_{version}_{deb_arch}.deb"
        if kind == "rpm":
            return f"rivulo-{version}-1.x86_64.rpm"
        if kind == "setup":
            suffix = "-Setup.exe"
    return bundle_name(version, system, machine or default_arch) + suffix


def desktop_assets(version):
    return {label: filename(version, kind) for kind, (label, _, _, _) in PACKAGES.items()}


def local_version(folder):
    """Read the candidate version from the DEB and require its canonical spelling."""
    debs = list(folder.glob("*.deb"))
    if len(debs) != 1:
        raise ValueError("Expected exactly one Rivulo DEB in the release directory")
    name = debs[0].name
    version = re.search(r"[0-9]+\.[0-9]+\.[0-9]+", name)
    if not version or name != filename(version[0], "deb"):
        raise ValueError(f"Unexpected DEB name: {name}")
    return version[0]


def check_distribution(folder, version, system, machine):
    """Check the exact, case-sensitive set before CI uploads the whole directory."""
    arch = architecture(machine)
    expected = {filename(version, kind) for kind, (_, os_name, cpu, _) in PACKAGES.items()
                if (os_name, cpu) == (system, arch)}
    actual = {p.name for p in folder.iterdir()}
    if not expected or actual != expected or any(not (folder / name).is_file() for name in expected):
        raise ValueError(f"Unexpected {system}/{arch} distribution: expected {sorted(expected)}, got {sorted(actual)}")
