"""Prepare a private, pinned framework checkout. No changes to sibling repos."""
from pathlib import Path
import subprocess

REV = "db19c1703c98196d5fcdba41f542a964e6dc285d"  # HuxerUI v0.10.0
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
    text = (text[:text.index("[dependencies]")] + '[dependencies]\nhuxerui.huxerui = { path = "../HuxerUI" }\n\n'
            + text[text.index("[targets."):])
    text += '\n[features.store-managed]\nsources = []\n'
    if text != manifest.read_text("utf8"):
        manifest.write_text(text, encoding="utf8", newline="\n")
    # Select exactly one Windows backend. The default still supports WiX.
    build = updater / "build.mcpp"
    original = 'mcpp::source((root + "/platform/windows/src/updater_windows.cpp").c_str());'
    replacement = '''const char* backend = mcpp::has_feature("store-managed")
            ? "/platform/windows/src/updater_store.cpp" : "/platform/windows/src/updater_windows.cpp";
        mcpp::source((root + backend).c_str());'''
    rules = build.read_text("utf8")
    if replacement not in rules:
        if rules.count(original) != 1:
            raise RuntimeError("DesktopUpdater platform selection changed")
        build.write_text(rules.replace(original, replacement), encoding="utf8", newline="\n")
    store = updater / "platform/windows/src/updater_store.cpp"
    source = (ROOT / "packaging/msix/updater_store.cpp").read_text("utf8")
    if not store.exists() or store.read_text("utf8") != source:
        store.write_text(source, encoding="utf8", newline="\n")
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
    # mcpp embeds [resources].icon as RT_GROUP_ICON 1. The CMake installer
    # uses the framework's app.rc template, which assigns the icon ID 101.
    adapter = DEST / "platform/windows/win32_adapter.cpp"
    text = adapter.read_text("utf8")
    if "window_class.hIcon =" not in text:
        anchor = "    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);"
        if text.count(anchor) != 1:
            raise RuntimeError("HuxerUI Windows window registration changed")
        icons = """
    auto icon = MAKEINTRESOURCEW(1);
    if (!FindResourceW(window_class.hInstance, icon, RT_GROUP_ICON)) {
      icon = MAKEINTRESOURCEW(101);
    }
    window_class.hIcon = static_cast<HICON>(LoadImageW(window_class.hInstance, icon, IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    window_class.hIconSm = static_cast<HICON>(LoadImageW(window_class.hInstance, icon, IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));"""
        text = text.replace(anchor, anchor + icons)
    # HuxerUI posts Show/Activate before WM_PAINT. Only the Win32 renderer
    # knows when the first frame has actually reached the swap chain.
    frame = adapter.with_name("rivulo_first_frame.h")
    source = (ROOT / "packaging/windows/first_frame.h").read_text("utf8")
    if not frame.exists() or frame.read_text("utf8") != source:
        frame.write_text(source, encoding="utf8", newline="\n")
    hooks = [
        ("#include <dwmapi.h>", '#include "rivulo_first_frame.h"'),
        ("  bool custom_chrome_ = false;", "  rivulo::FirstFrame first_frame_;"),
        ("      HUXERUI_DISCARD(DwmSetWindowAttribute(window_, dwm_corner_preference, &round_corners, sizeof(round_corners)));",
         "      first_frame_.prepare(window_);"),
        ("      if (render_result == Win32RenderResult::Presented) capture_revision_ = committed_frame_->revision;",
         "      if (render_result == Win32RenderResult::Presented) first_frame_.reveal(window);"),
        ("    case WM_TIMER:", "      if (first_frame_.onTimer(window, w_param)) return 0;"),
    ]
    for anchor, hook in hooks:
        if text.count(anchor) != 1:
            raise RuntimeError(f"HuxerUI first frame hook changed: {anchor}")
        if hook not in text:
            text = text.replace(anchor, anchor + "\n" + hook)
    if text != adapter.read_text("utf8"):
        adapter.write_text(text, encoding="utf8", newline="\n")
    # Preserve the notification ID while giving the user-facing shortcut a
    # readable name. Use the same path for registration and unregistration.
    windows = DEST / "platform/windows"
    helper = windows / "rivulo_notification_shortcut.h"
    source = (ROOT / "packaging/windows/notification_shortcut.h").read_text("utf8")
    if not helper.exists() or helper.read_text("utf8") != source:
        helper.write_text(source, encoding="utf8", newline="\n")
    app = windows / "win32_application.cpp"
    text = app.read_text("utf8")
    if "rivulo::notificationShortcut(" not in text:
        anchor = "  const auto shortcut = NotificationShortcutPath(identity.app_id);"
        if text.count(anchor) != 2:
            raise RuntimeError("HuxerUI notification shortcut registration changed")
        replacement = """  const auto shortcut = rivulo::notificationShortcut(
      NotificationShortcutPath(identity.app_id),
      [&](const auto& path) { return MatchesNotificationShortcut(path, identity, executable); });"""
        text = text.replace(anchor, replacement)
        text = text.replace("#include <windows.h>", '#include <windows.h>\n#include "rivulo_notification_shortcut.h"', 1)
        app.write_text(text, encoding="utf8", newline="\n")
    # Use the framework's CMake installer UI, not mcpp's generic bootstrapper.
    # The latter also provisions curl-for-win during ordinary app builds.
    rules = DEST / "buildtools/mcpp/huxerui-build-rules"
    manifest = rules / "mcpp.toml"
    source = rules / "src/packaging.cpp"
    text = source.read_text("utf8")
    if "import mcpp.dist.wix;" in text:
        first = text.index("// WiX harvests the whole directory.")
        last = text.index("bool configure_apple(", first)
        text = (text[:first] + text[last:]).replace("import mcpp.dist.wix;\n", "")
        text = text.replace('    if (os == "windows") return programs(configure_windows);\n', "")
        source.write_text(text, encoding="utf8", newline="\n")
    config = manifest.read_text("utf8")
    if '"dist-wix"' in config:
        manifest.write_text(config.replace(' "dist-wix",', ''), encoding="utf8", newline="\n")


if __name__ == "__main__":
    main()
