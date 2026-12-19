"""Prepare a private, pinned framework checkout. No changes to sibling repos."""
from pathlib import Path
import subprocess

REV = "f867c9ee0a9ad258d9c58a02c3fadd557a5ac1a2"
REMOTE = "https://github.com/FarnaHerry/HuxerUI.git"
ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / ".deps" / "HuxerUI"


def git(*args):
    subprocess.run(["git", "-C", DEST, *args], check=True)


def main():
    if not DEST.exists():
        DEST.mkdir(parents=True)
        git("init", "-q")
    if not (DEST / ".git").is_dir():
        raise SystemExit(f"Not a git checkout: {DEST}")
    sibling = ROOT.parent / "HuxerUI"
    if (sibling / ".git").exists():
        if subprocess.run(["git", "-C", sibling, "cat-file", "-e", REV]).returncode == 0:
            git("fetch", "-q", "--no-tags", sibling.as_uri(), REV)
    if subprocess.run(["git", "-C", DEST, "cat-file", "-e", REV], stderr=subprocess.DEVNULL).returncode:
        git("fetch", "--depth=1", REMOTE, REV)
    git("checkout", "-q", "--detach", REV)
    # mcpp embeds [resources].icon as RT_GROUP_ICON 1. HUI uses this ID for
    # both the taskbar window and the UI window, at the system's icon sizes.
    framework = DEST / "mcpp.toml"
    config = framework.read_text("utf8")
    icon = '"HUXERUI_WINDOWS_APPLICATION_ICON_RESOURCE_ID=1"'
    if icon not in config:
        anchor = 'defines  = ["UNICODE",'
        if anchor not in config:
            raise RuntimeError("HuxerUI Windows build configuration changed")
        framework.write_text(config.replace(anchor, anchor + " " + icon + ","), encoding="utf8", newline="\n")
    # Use the framework's CMake installer UI, not mcpp's generic bootstrapper.
    # The latter also provisions curl-for-win during ordinary app builds.
    rules = DEST / "buildtools/mcpp/huxerui-build-rules"
    manifest = rules / "mcpp.toml"
    source = rules / "src/rules.cppm"
    text = source.read_text("utf8")
    if "import mcpp.dist.wix;" in text:
        first = text.index("        mcpp::dist::wix::options installer;")
        last = text.index("    } else if (os == \"macos\"", first)
        text = (text[:first] + text[last:]).replace("import mcpp.dist.wix;\n", "")
        source.write_text(text, encoding="utf8", newline="\n")
    config = manifest.read_text("utf8")
    if '"dist-wix"' in config:
        manifest.write_text(config.replace(', "dist-wix"', ''), encoding="utf8", newline="\n")


if __name__ == "__main__":
    main()
