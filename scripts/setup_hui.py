"""Prepare a private, pinned framework checkout. No changes to sibling repos."""
from pathlib import Path
import subprocess

REV = "0c263e509c9ebdf51222174e546b08bf674c5c0b"  # v0.8.0
UPDATER = "3ea94ff55c507e5bb4f879452f1226c7b6d08f8b"
ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / ".deps" / "HuxerUI"


def checkout(name, rev):
    dest = ROOT / ".deps" / name

    def git(*args):
        subprocess.run(["git", "-C", dest, *args], check=True)

    if not dest.exists():
        dest.mkdir(parents=True)
        git("init", "-q")
    if not (dest / ".git").is_dir():
        raise SystemExit(f"Not a git checkout: {dest}")
    sibling = ROOT.parent / name
    if (sibling / ".git").exists():
        if subprocess.run(["git", "-C", sibling, "cat-file", "-e", rev], stderr=subprocess.DEVNULL).returncode == 0:
            git("fetch", "-q", "--no-tags", sibling.as_uri(), rev)
    if subprocess.run(["git", "-C", dest, "cat-file", "-e", rev], stderr=subprocess.DEVNULL).returncode:
        git("fetch", "--depth=1", f"https://github.com/HuxerUI/{name}.git", rev)
    head = subprocess.run(["git", "-C", dest, "rev-parse", "--verify", "HEAD"],
                          capture_output=True, text=True).stdout.strip()
    if head and head != rev:
        git("stash", "push", "-q", "-m", "Preserve local dependency patches before upgrade")
    git("checkout", "-q", "--detach", rev)
    return dest


def main():
    checkout("HuxerUI", REV)
    updater = checkout("Lib-DesktopUpdater", UPDATER)
    # Native WiX, ditto and AppImage handoffs don't use Lib-Archive. Reject
    # generic archive installs instead of shipping the optional extractor.
    manifest = updater / "mcpp.toml"
    text = subprocess.check_output(["git", "-C", updater, "show", "HEAD:mcpp.toml"], text=True)
    text = (text[:text.index("[dependencies]")] + '[dependencies]\nhuxerui = { path = "../HuxerUI" }\n\n'
            + text[text.index("[targets."):])
    if text != manifest.read_text("utf8"):
        manifest.write_text(text, encoding="utf8", newline="\n")
    extractor = updater / "src/archive_extract.cpp"
    native_only = (ROOT / "packaging/native_only.cpp").read_text("utf8")
    if native_only != extractor.read_text("utf8"):
        extractor.write_text(native_only, encoding="utf8", newline="\n")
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
