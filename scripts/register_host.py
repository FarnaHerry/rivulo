"""Register the unpacked Chromium extension for the invoking user, on request."""
import argparse
import json
import os
import re
import sys
from pathlib import Path

NAME = "io.github.farnaherry.rivulo"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("executable", type=Path)
parser.add_argument("extension_id", nargs="+", help="One or more verified developer or store IDs")
parser.add_argument("--browser", choices=("chrome", "edge", "chromium"), default="chrome")
args = parser.parse_args()
if not all(re.fullmatch("[a-p]{32}", item) for item in args.extension_id) or not args.executable.is_file():
    parser.error("Expected the Rivulo executable and a Chromium extension ID")
if sys.platform == "win32":
    import winreg
    dest = Path(os.environ["LOCALAPPDATA"]) / "Rivulo"
elif sys.platform == "darwin":
    product = {"chrome": "Google/Chrome", "edge": "Microsoft Edge", "chromium": "Chromium"}
    dest = Path.home() / "Library/Application Support" / product[args.browser]
else:
    product = {"chrome": "google-chrome", "edge": "microsoft-edge", "chromium": "chromium"}
    dest = Path(os.getenv("XDG_CONFIG_HOME") or Path.home() / ".config") / product[args.browser]
dest = dest / "NativeMessagingHosts"
dest.mkdir(parents=True, exist_ok=True)
manifest = dest / (NAME + ".json")
manifest.write_text(json.dumps({
    "name": NAME, "description": "Rivulo link inbox", "type": "stdio",
    "path": str(args.executable.resolve()),
    "allowed_origins": [f"chrome-extension://{item}/" for item in dict.fromkeys(args.extension_id)]
}, indent=2), encoding="utf8")
if sys.platform == "win32":
    product = {"chrome": r"Google\Chrome", "edge": r"Microsoft\Edge", "chromium": "Chromium"}
    key = rf"Software\{product[args.browser]}\NativeMessagingHosts\{NAME}"
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key) as host:
        winreg.SetValueEx(host, None, 0, winreg.REG_SZ, str(manifest))
print(manifest)
