"""Stage & test a release outside the checkout. Run on the matching OS in CI."""
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import tomllib
import zipfile

from release_names import architecture, bundle_name, check_distribution, filename

ROOT = Path(__file__).resolve().parents[1]
VERSION = tomllib.loads((ROOT / "mcpp.toml").read_text())["package"]["version"]
DIST = ROOT / "target/dist"
EXTENSION = ROOT / "vendor/rivulo-extension/extension"
WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"
SUFFIX = ".exe" if WINDOWS else ""
ENGINE = "aria2-next" + SUFFIX
PROGRAM = "rivulo" + SUFFIX
APP_ID = "io.github.farnaherry.rivulo"
ARCH = architecture(platform.machine())
SYSTEM = {"darwin": "macos", "win32": "windows", "linux": "linux"}[sys.platform]


def artifact(kind):
    return filename(VERSION, kind, ARCH)


def report_distribution():
    # A local dist directory may also contain earlier releases. CI uploads everything.
    if os.environ.get("GITHUB_ACTIONS") == "true":
        check_distribution(DIST, VERSION, SYSTEM, ARCH)
        with open(os.environ["GITHUB_ENV"], "a", encoding="utf8") as output:
            print(f"RIVULO_BUNDLE={bundle_name(VERSION, SYSTEM, ARCH)}", file=output)
    for path in sorted(DIST.glob(f"Rivulo-{VERSION}-*")):
        print(digest(path), path.name)


def run(*args, **kwargs):
    print("+", *args, flush=True)
    subprocess.run(args, check=True, **kwargs)


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def windows_release():
    # Newer mcpp shares .build across targets. CI still uses the per-platform layout.
    builds = set()
    for layout in (".build", f"{ARCH}-windows-msvc"):
        for exe in (ROOT / "target" / layout).glob("*/bin/rivulo.exe"):
            result = exe.parents[1] / "result.json"
            if not result.is_file():
                continue
            data = json.loads(result.read_text(encoding="utf8"))["data"]
            config = data["configuration"]
            if (data["status"] == "ok" and config["profile"] == "release"
                    and config["triple"] == f"{ARCH}-pc-windows-msvc"):
                builds.add(exe.resolve())
    if len(builds) != 1:
        raise SystemExit(f"Expected one successful {ARCH} release build")
    return builds.pop()


def check_windows_updater(image, *, store):
    # mcpp reuses the same release output directory when features change.
    # Inspect the backend's capability message in the actual linked image.
    managed = b"Microsoft Store manages Rivulo updates" in image
    standalone = b"Application is packaged as MSIX / Microsoft Store and managed externally" in image
    if managed != store or standalone == store:
        features = " --features Lib-DesktopUpdater/store-managed" if store else ""
        raise SystemExit("Unexpected Windows updater backend. Run mcpp build --release" + features)


def stage(folder, *, exe=None, store=False):
    if exe is None:
        if WINDOWS:
            exe = windows_release()
        else:
            exe, = (ROOT / "target").glob(f"*/*/bin/{PROGRAM}")
    if WINDOWS:
        check_windows_updater(exe.read_bytes(), store=store)
    output = exe.parent
    binary = folder / "Contents/MacOS" if MAC else folder
    docs = folder / "Contents/Resources" if MAC else folder
    copy(exe, binary / PROGRAM)
    shutil.copytree(EXTENSION, docs / "extension")
    copy(ROOT / "engines" / ENGINE, binary / "engines" / ENGINE)
    if MAC:
        shutil.copytree(output / "rivulo.app/Contents/Resources/HuxerUI", docs / "HuxerUI")
    else:
        shutil.copytree(output / "rivulo.resources", binary / "rivulo.resources")
    for dll in output.glob("*.dll"):
        copy(dll, binary / dll.name)
    for doc in ("LICENSE", "THIRD-PARTY-NOTICES.md"):
        copy(ROOT / doc, docs / doc)
    if store:
        copy(ROOT / "packaging/msix/help.md", docs / "README.md")
    else:
        for doc in ("README.md", "docs/user-guide.md", "docs/browser-extension.md", "docs/cli.md"):
            copy(ROOT / doc, docs / doc)
    shutil.copytree(ROOT / "packaging/licenses", docs / "licenses")
    copy(ROOT / ".deps/HuxerUI/LICENSE", docs / "licenses/HuxerUI.txt")
    copy(ROOT / ".deps/Lib-DesktopUpdater/LICENSE", docs / "licenses/Lib-DesktopUpdater.txt")
    copy(ROOT / "engines/checksums.sha256", docs / "licenses/engine.sha256")
    return binary


def verify(binary, gui=False):
    exe = binary / PROGRAM
    print("Checking", exe, flush=True)
    docs = binary.parent / "Resources" if MAC else binary
    for source in EXTENSION.rglob("*"):
        if source.is_file():
            assert digest(docs / "extension" / source.relative_to(EXTENSION)) == digest(source)
    assert digest(binary / "engines" / ENGINE) == digest(ROOT / "engines" / ENGINE)
    with tempfile.TemporaryDirectory() as cwd:
        env = dict(os.environ, RIVULO_STATE_DIR=cwd, RIVULO_UI_SMOKE="1")
        for key in ["LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FALLBACK_LIBRARY_PATH"]:
            env.pop(key, None)
        if WINDOWS:
            env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
        version = subprocess.check_output([exe, "engine"], timeout=40, cwd=cwd, env=env)
        print(version, flush=True)
        assert b"aria2-next " in version
        if gui:
            run(exe, cwd=cwd, env=env, timeout=45)


SETUP_BUILD = ROOT / "target/windows-setup"
SETUP_NAME = artifact("setup")


def windows_prepare(tmp):
    folder = tmp / "Rivulo"
    stage(folder)
    copy(ROOT / "packaging/windows/WiX.txt", folder / "licenses/WiX.txt")
    run("cmake", "-S", ROOT / "packaging/windows", "-B", SETUP_BUILD, "-A", "x64", f"-DRIVULO_VERSION={VERSION}")
    run("cmake", "--build", SETUP_BUILD, "--config", "Release", "--target", "rivulo_installer", "--parallel", "4")
    plan = json.loads((SETUP_BUILD / "Release/installer.json").read_text("utf8"))
    run("cmake", "--install", SETUP_BUILD, "--config", "Release", "--component", plan["installComponent"],
        "--prefix", tmp / "installer")
    for source in ["Bundle.wxs", "Package.wxs"]:
        if f'Version="{VERSION}"' not in (SETUP_BUILD / "shell" / source).read_text("utf8"):
            raise ValueError("Installer version does not match mcpp.toml")
    return plan


def windows_msi(tmp, plan):
    folder = tmp / "Rivulo"
    archive = DIST / artifact("portable")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for file in folder.rglob("*"):
            if file.is_file():
                z.write(file, file.relative_to(tmp))
    with zipfile.ZipFile(archive) as z:
        z.extractall(tmp / "zip")
    verify(tmp / "zip/Rivulo", True)

    # Only MSI owns this marker. A portable ZIP must never launch an in-place MSI upgrade.
    (folder / "rivulo.msi-install").write_text(VERSION, encoding="ascii")
    shell = SETUP_BUILD / "shell"
    run(plan["wix"], "build", shell / "Package.wxs", "-arch", "x64", "-bindpath", f"Application={folder}",
        "-bindpath", f"Project={shell}", "-out", tmp / "rivulo.msi", cwd=tmp)


def windows_bundle(tmp, plan):
    shell, wizard = SETUP_BUILD / "shell", tmp / "installer"
    payloads = tmp / "payloads.wxs"
    run("cmake", f"-DHUXERUI_WIX_PAYLOAD_DIRECTORY={wizard.as_posix()}",
        f"-DHUXERUI_WIX_PAYLOAD_EXECUTABLE={plan['installer']}",
        f"-DHUXERUI_WIX_PAYLOAD_OUTPUT={payloads.as_posix()}",
        "-P", ROOT / ".deps/HuxerUI/cmake/HuxerUIGenerateWixPayloads.cmake")
    run(plan["wix"], "build", shell / "Bundle.wxs", payloads, "-arch", "x64",
        "-bindpath", f"Installer={wizard}", "-bindpath", f"Package={tmp}", "-bindpath", f"Project={shell}",
        "-out", tmp / SETUP_NAME, cwd=tmp)


def windows_finish(tmp):
    folder = tmp / "Rivulo"
    installer = DIST / SETUP_NAME
    copy(tmp / installer.name, installer)
    if os.environ.get("RUNNER_ENVIRONMENT") == "github-hosted":
        installed = Path(os.environ["ProgramFiles"]) / "Rivulo"
        if installed.exists():
            raise RuntimeError("Expected a clean runner")
        for action in ("install", "uninstall"):
            log = tmp / (action + ".log")
            try:
                run(installer, "-" + action, "-quiet", "-norestart", "-log", log, timeout=150)
            except subprocess.SubprocessError:
                if log.exists():
                    print(log.read_text("utf8", errors="replace")[-3000:])
                raise
            if action == "install":
                verify(installed, True)
                for file in folder.rglob("*"):
                    if file.is_file():
                        assert digest(file) == digest(installed / file.relative_to(folder))
        assert not (installed / PROGRAM).exists()


def windows(tmp):
    plan = windows_prepare(tmp)
    windows_msi(tmp, plan)
    windows_bundle(tmp, plan)
    windows_finish(tmp)


def macos(tmp):
    app = tmp / "Rivulo.app"
    binary = stage(app)
    run("otool", "-L", binary / PROGRAM)
    icons = tmp / "Rivulo.iconset"
    icons.mkdir()
    for n in [16, 32, 128, 256, 512]:
        for scale in (1, 2):
            suffix = "@2x" if scale == 2 else ""
            run("sips", "-Z", str(n * scale), ROOT / "assets/rivulo.png", "--out",
                icons / f"icon_{n}x{n}{suffix}.png")
    run("iconutil", "-c", "icns", icons, "-o", app / "Contents/Resources/Rivulo.icns")
    plist = dict(CFBundleIdentifier=APP_ID, CFBundleName="Rivulo", CFBundleExecutable=PROGRAM,
                 CFBundlePackageType="APPL", CFBundleIconFile="Rivulo.icns",
                 CFBundleDocumentTypes=[dict(CFBundleTypeName="BitTorrent", CFBundleTypeRole="Viewer",
                                             LSHandlerRank="Alternate", LSItemContentTypes=["org.bittorrent.torrent"])],
                 UTImportedTypeDeclarations=[dict(UTTypeIdentifier="org.bittorrent.torrent",
                                                  UTTypeConformsTo=["public.data"],
                                                  UTTypeTagSpecification={"public.filename-extension": ["torrent"],
                                                                          "public.mime-type": "application/x-bittorrent"})],
                 CFBundleURLTypes=[dict(CFBundleURLName=APP_ID + "." + scheme, CFBundleURLSchemes=[scheme],
                                        CFBundleTypeRole="Viewer") for scheme in ("magnet", "ed2k")],
                 CFBundleVersion=VERSION, CFBundleShortVersionString=VERSION,
                 NSHighResolutionCapable=True, NSPrincipalClass="NSApplication")
    (app / "Contents/Info.plist").write_bytes(plistlib.dumps(plist))
    run("codesign", "--force", "--sign", "-", app)
    run("codesign", "--verify", "--strict", "--verbose", app)
    archive = DIST / artifact("macos")
    run("ditto", "-c", "-k", "--keepParent", app, archive)
    run("ditto", "-x", "-k", archive, tmp / "zip")
    verify(tmp / "zip/Rivulo.app/Contents/MacOS", True)


def verify_linux_window(exe, tmp):
    # Xvfb has no installed Rivulo launcher. The portable bundle must supply a real icon.
    env = dict(os.environ, GDK_BACKEND="x11", RIVULO_STATE_DIR=str(tmp / "window-state"), RIVULO_UI_SMOKE="1")
    with subprocess.Popen([exe], env=env, cwd=tmp) as app:
        props = ""
        deadline = time.monotonic() + 20
        while app.poll() is None and time.monotonic() < deadline:
            result = subprocess.run(["xprop", "-name", "Rivulo", "-len", "64", "-f", "_NET_WM_ICON", "32c",
                                     "WM_CLASS", "_NET_WM_ICON"], capture_output=True, text=True)
            if not result.returncode:
                props = result.stdout
                if re.search(r"_NET_WM_ICON.*= [1-9]", props):
                    break
            time.sleep(.05)
        assert app.wait(timeout=10) == 0
        print("X11 taskbar properties", props[:250], flush=True)
        assert re.search(r'WM_CLASS.*"rivulo"', props, re.I), props
        assert re.search(r"_NET_WM_ICON.*= [1-9]", props), props


def linux(tmp):
    tree = tmp / "root"
    binary = stage(tree / "opt/rivulo")
    icon = ROOT / "assets/rivulo.png"
    for size, src in [(64, ROOT / "resources/images/rivulo.png"), (128, ROOT / "assets/rivulo-128.png"),
                      (512, icon)]:
        relative = f"icons/hicolor/{size}x{size}/apps/rivulo.png"
        copy(src, binary / relative)
        copy(src, tree / "usr/share" / relative)
    exe = binary / PROGRAM
    run("readelf", "-d", exe)
    # mcpp adds its compiler runtime directories even when the executable only
    # needs the system stack. Resolve the transitive GTK dependencies afresh.
    run("patchelf", "--remove-rpath", exe)
    run("patchelf", "--set-interpreter", "/lib64/ld-linux-x86-64.so.2", exe)
    libraries = subprocess.check_output(["ldd", exe], text=True,
                                        env={"PATH": "/usr/bin:/bin"})
    print(libraries)
    for line in libraries.splitlines():
        if "not found" in line or (" => /" in line and
                not line.split(" => ")[1].startswith(("/lib/", "/usr/lib/", "/lib64/"))):
            raise ValueError("Unexpected non-system runtime: " + line)
    verify(binary, True)
    if os.environ.get("GDK_BACKEND") == "x11" and shutil.which("xprop"):
        verify_linux_window(exe, tmp)
    with tarfile.open(DIST / artifact("tar"), "w:gz") as archive:
        archive.add(binary, arcname="Rivulo")
    with tarfile.open(DIST / artifact("tar")) as archive:
        archive.extractall(tmp / "tar", filter="data")
    verify(tmp / "tar/Rivulo")
    desktop = ROOT / "packaging/rivulo.desktop"
    copy(desktop, tree / "usr/share/applications/rivulo.desktop")
    (tree / "usr/bin").mkdir(parents=True)
    (tree / "usr/bin/rivulo").symlink_to("/opt/rivulo/rivulo")

    native_packages(tmp, tree)
    appimage(tmp, binary, desktop, icon)


def native_packages(tmp, tree):
    from linux_repo import package_hooks

    post, postun = package_hooks(tree, "dnf")
    spec = (ROOT / "packaging/linux.spec").read_text()
    (tmp / "rivulo.spec").write_text(spec.replace("@VERSION@", VERSION).replace("@TREE@", str(tree))
                                   .replace("@POST@", post).replace("@POSTUN@", postun))
    run("rpmbuild", "--define", f"_topdir {tmp / 'rpm'}", "-bb", tmp / "rivulo.spec")
    built_rpm, = (tmp / "rpm/RPMS").rglob("*.rpm")
    rpm = DIST / artifact("rpm")
    copy(built_rpm, rpm)
    run("rpm", "-qpR", rpm)
    extract = tmp / "rpm-files"
    extract.mkdir()
    run("bash", "-euo", "pipefail", "-c", 'rpm2cpio "$1" | cpio -idm', "extract", rpm, cwd=extract)
    verify(extract / "opt/rivulo")

    deb = DIST / artifact("deb")
    (tree / "DEBIAN").mkdir()
    (tree / "DEBIAN/control").write_text(
        (ROOT / "packaging/control").read_text().replace("@VERSION@", VERSION))
    for name, script in zip(("postinst", "postrm"), package_hooks(tree, "apt"), strict=True):
        path = tree / "DEBIAN" / name
        path.write_text("#!/bin/sh\n" + script)
        path.chmod(0o755)
    run("dpkg-deb", "--root-owner-group", "--build", tree, deb)
    run("dpkg-deb", "-x", deb, tmp / "deb")
    verify(tmp / "deb/opt/rivulo")


def appimage(tmp, binary, desktop, icon):
    app = tmp / "Rivulo.AppDir"
    shutil.copytree(binary, app / "usr/bin")
    copy(desktop, app / "rivulo.desktop")
    copy(icon, app / "rivulo.png")
    (app / ".DirIcon").symlink_to("rivulo.png")
    (app / "AppRun").symlink_to("usr/bin/rivulo")
    tool = tmp / "appimagetool"
    run("curl", "-fLsS", "--retry", "4", "-o", tool,
        "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage")
    if digest(tool) != "e8c1169c4af66c3184d7ee110713d4be04befe671fa358e2c1591ee840553b03":
        raise ValueError("Check appimagetool upstream digest before updating")
    runtime = tmp / "runtime-x86_64"
    run("curl", "-fLsS", "--retry", "4", "-o", runtime,
        "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64")
    if digest(runtime) != "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46":
        raise ValueError("Check AppImage runtime digest before updating")
    tool.chmod(0o755)
    image = DIST / artifact("appimage")
    run(tool, "--appimage-extract-and-run", "--runtime-file", runtime, app, image, cwd=tmp,
        env=dict(os.environ, ARCH="x86_64"))
    run(image, "--appimage-extract", cwd=tmp, stdout=subprocess.DEVNULL)
    verify(tmp / "squashfs-root/usr/bin")
    run(image, "--appimage-extract-and-run", "engine", cwd=tmp,
        env=dict(os.environ, RIVULO_STATE_DIR=str(tmp / "state")), timeout=45)


if __name__ == "__main__":
    if sys.argv[1:]:
        raise SystemExit("For extension ZIPs, use scripts/package.py in FarnaHerry/rivulo-extension")
    if not (EXTENSION / "manifest.json").is_file():
        raise SystemExit("Run git submodule update --init vendor/rivulo-extension before packaging")
    DIST.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="rivulo-") as work:
        (windows if WINDOWS else macos if MAC else linux)(Path(work).resolve())
    report_distribution()
