"""Advance one step of the Windows release build after each SignPath approval."""
import argparse
import json
import os
from pathlib import Path

import package


WORK = package.ROOT / "target/signing"
FILES = {
    "app": {"rivulo.exe": "Rivulo/rivulo.exe", "rivulo-Installer.exe": "installer/rivulo-Installer.exe"},
    "msi": {"rivulo.msi": "rivulo.msi"},
    "burn": {"rivulo-burn.exe": "engine.exe"},
    "setup": {"rivulo-Setup.exe": package.SETUP_NAME},
}


def request(profile):
    for name, source in FILES[profile].items():
        package.copy(WORK / source, WORK / "request" / profile / name)


def accept(profile):
    folder = WORK / "signed" / profile
    files = FILES[profile]
    if set(folder.iterdir()) != {folder / name for name in files}:
        raise ValueError(f"Unexpected signed payload for {profile}")
    for name in files:
        package.run("pwsh", "-NoProfile", "-File", Path(__file__).with_name("verify_windows.ps1"),
                    folder / name, package.VERSION)
    for name, target in files.items():
        package.copy(folder / name, WORK / target)


def advance(step):
    if step == "prepare":
        WORK.mkdir()
        package.DIST.mkdir()
        package.windows_prepare(WORK)
        request("app")
        if "GITHUB_ENV" in os.environ:
            with open(os.environ["GITHUB_ENV"], "a", encoding="utf8") as output:
                print(f"RIVULO_VERSION={package.VERSION}", file=output)
        return

    accept(step)
    plan = json.loads((package.SETUP_BUILD / "Release/installer.json").read_text("utf8"))
    if step == "app":
        package.windows_msi(WORK, plan)
        request("msi")
    elif step == "msi":
        package.windows_bundle(WORK, plan)
        package.run(plan["wix"], "burn", "detach", WORK / package.SETUP_NAME, "-engine", WORK / "engine.exe")
        request("burn")
    elif step == "burn":
        bundle = WORK / package.SETUP_NAME
        original = bundle.rename(WORK / "original.exe")
        package.run(plan["wix"], "burn", "reattach", original, "-engine", WORK / "engine.exe", "-o", bundle)
        request("setup")
    elif step == "setup":
        package.windows_finish(WORK)
        for artifact in package.DIST.iterdir():
            print(package.digest(artifact), artifact.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=["prepare", *FILES])
    advance(parser.parse_args().step)
