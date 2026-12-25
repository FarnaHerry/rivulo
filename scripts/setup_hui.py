"""Prepare a private, pinned framework checkout. No changes to sibling repos."""
from pathlib import Path
import subprocess

REV = "a46f561aeba05195471a8731534946593d6b187d"  # v0.9.0
UPDATER = "1dcde48b0ebc629d43b4564bcaeed5556cfb6776"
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
    # Fix Windows Burn handoff: drop conflicting DETACHED_PROCESS flag, avoid the
    # PowerShell automatic $args variable, fix missing spaces before elseif/else,
    # guard null ExitCode, and record an installer log next to update-state.json.
    win_updater = updater / "platform/windows/src/updater_windows.cpp"
    win_text = subprocess.check_output(
        ["git", "-C", updater, "show", "HEAD:platform/windows/src/updater_windows.cpp"], text=True
    )
    old_flags = "  const DWORD flags = DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW;"
    new_flags = "  const DWORD flags = CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW;"
    old_script = (
        '    L"try { Wait-Process -Id $pidVal -Timeout 60 -ErrorAction SilentlyContinue } catch {};"\n'
        '    L"$args = @();"\n'
        '    L"if ($mode -eq \'passive\') { $args = @(\'/passive\', \'/norestart\') }"\n'
        '    L"elseif ($mode -eq \'quiet\') { $args = @(\'/quiet\', \'/norestart\') };"\n'
        '    L"try {"\n'
        '    L"  if ($args.Count -gt 0) { $p = Start-Process -FilePath $installer -ArgumentList $args -Wait -PassThru }"\n'
        '    L"  else { $p = Start-Process -FilePath $installer -Wait -PassThru };"\n'
        '    L"  $code = $p.ExitCode;"'
    )
    new_script = (
        '    L"$logFile = Join-Path (Split-Path -Parent $stateFile) \'installer.log\';"\n'
        '    L"try { Wait-Process -Id $pidVal -Timeout 60 -ErrorAction SilentlyContinue } catch {};"\n'
        '    L"$installArgs = @();"\n'
        '    L"if ($mode -eq \'passive\') { $installArgs = @(\'/passive\', \'/norestart\', \'/log\', ([char]34 + $logFile + [char]34)) } "\n'
        '    L"elseif ($mode -eq \'quiet\') { $installArgs = @(\'/quiet\', \'/norestart\', \'/log\', ([char]34 + $logFile + [char]34)) };"\n'
        '    L"try {"\n'
        '    L"  if ($installArgs.Count -gt 0) { $p = Start-Process -FilePath $installer -ArgumentList $installArgs -Wait -PassThru } "\n'
        '    L"else { $p = Start-Process -FilePath $installer -Wait -PassThru };"\n'
        '    L"  $code = if ($null -ne $p) { $p.ExitCode } else { -1 };"'
    )
    if old_flags not in win_text or old_script not in win_text:
        raise RuntimeError("Lib-DesktopUpdater Windows handoff code changed")
    win_text = win_text.replace(old_flags, new_flags, 1).replace(old_script, new_script, 1)
    if win_text != win_updater.read_text("utf8"):
        win_updater.write_text(win_text, encoding="utf8", newline="\n")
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
    text = subprocess.check_output(
        ["git", "-C", DEST, "show", "HEAD:buildtools/mcpp/huxerui-build-rules/src/rules.cppm"], text=True
    )
    if "import mcpp.dist.wix;" in text:
        helper_start = text.index("// WiX harvests the whole directory.")
        helper_end = text.index("inline bool plan_packages(", helper_start)
        text = text[:helper_start] + text[helper_end:]
        first = text.index("        mcpp::dist::wix::options installer;")
        last = text.index('    } else if (os == "macos"', first)
        text = (text[:first] + text[last:]).replace("import mcpp.dist.wix;\n", "")
    if text != source.read_text("utf8"):
        source.write_text(text, encoding="utf8", newline="\n")
    config = manifest.read_text("utf8")
    if '"dist-wix"' in config:
        manifest.write_text(config.replace(', "dist-wix"', ''), encoding="utf8", newline="\n")


if __name__ == "__main__":
    main()
