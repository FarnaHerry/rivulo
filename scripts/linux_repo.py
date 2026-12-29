"""Repository settings shared by the native packages and the Pages installer."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = "https://farnaherry.github.io/rivulo"
KEY = ROOT / "packaging/rivulo.asc"
APT_CONFIG = f"deb [arch=amd64 signed-by=/etc/apt/keyrings/rivulo.asc] {BASE}/apt stable main"
RPM_CONFIG = (ROOT / "website/rivulo.repo").read_text("utf8").replace("@BASE@", BASE).strip()


def package_hooks(tree, manager):
    """Stage the offline key and source, and render the two package lifecycle hooks."""
    repo = tree / "usr/share/rivulo/repository"
    repo.mkdir(parents=True, exist_ok=True)
    (repo / "rivulo.asc").write_bytes(KEY.read_bytes())
    (repo / "source").write_text((APT_CONFIG if manager == "apt" else RPM_CONFIG) + "\n")

    def hook(action):
        script = (ROOT / f"packaging/repo-{action}.sh").read_text()
        return script.replace("@MANAGER@", manager).replace("@BASE@", BASE)

    return hook("install"), hook("remove")
