# Rivulo · Microsoft Store capability review

This document describes the Windows 11 MSIX build and its verification procedure. Match test reports to the exact package version and SHA-256 before submission.

## Request for unvirtualizedResources

Rivulo is a desktop download manager. A user can choose a browser in **Extensions** and select **Install from store** or **Quick install**. Only then does Rivulo register a native messaging host for that browser. The browser runs outside the MSIX package and must be able to read both a per-user registry value and the JSON file it names. A package-private registration cannot provide that discovery mechanism.

The Windows 11 package requests **only four host-specific HKCU exceptions**. We removed both file system exceptions. There is no global virtualization opt-out or Windows 10 fallback. The exceptions do not cover settings, the task database, download history, the inbox, offline extension code or browser profiles. No service, elevated installer or network listener is used for native messaging.

Before uninstalling, users can choose **Disconnect all browsers** to unregister the host and remove its manifests. Standard Windows removal deletes the package's LocalState files and execution alias. Excluded registry keys can survive and reference a missing file. Starting the desktop normally after reinstall checks for these stale mappings before the user can reconnect. A current portable build also supports **disconnect-msix** after removal. No uninstall script, scheduled task or persistent cleanup agent is installed.

## Registration inventory

Each key is under HKEY_CURRENT_USER\Software. Append the exact suffix \NativeMessagingHosts\io.github.farnaherry.rivulo to each browser path below. Its default REG_SZ contains the absolute path to the indicated JSON file. Windows can create empty keys on activation. An empty key has no host path and cannot connect the browser. The LocalState root for the submitted package is `%LOCALAPPDATA%\Packages\farna.Rivulo_kghzxjve4eqxj\LocalState`.

| Browser | Browser path | Directory under LocalState | Example |
| --- | --- | --- | --- |
| Google Chrome | Google\Chrome | NativeMessagingHosts | [Chromium JSON](chromium.json) |
| Microsoft Edge | Microsoft\Edge | NativeMessagingHosts | [Chromium JSON](chromium.json) |
| Chromium | Chromium | NativeMessagingHosts | [Chromium JSON](chromium.json) |
| Firefox | Mozilla | FirefoxNativeMessagingHosts | [Firefox JSON](firefox.json) |

Both files are named **io.github.farnaherry.rivulo.json**. The samples use a fictitious Reviewer profile. The actual path field is the expanded %LOCALAPPDATA%\Microsoft\WindowsApps\rivulo.exe execution alias. The two directories hold configuration only. Quick install places unpacked extension code in package LocalState. The user confirms extension installation in the browser.

| Build | Authorized identifier |
| --- | --- |
| [Chrome Web Store](https://chromewebstore.google.com/detail/ekiigopgflgldpmhahaekgaikohpkmop) | ekiigopgflgldpmhahaekgaikohpkmop |
| [Microsoft Edge Add-ons](https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje) | jodppeimahjgpgcchmcaapiocmjkhhje |
| Bundled unpacked Chromium extension | dllnolbmaaleimcjeamjhaepbbbbiemd |
| [Firefox Add-ons](https://addons.mozilla.org/firefox/addon/rivulo/) and bundled Firefox extension | rivulo@farnaherry.github.io |

## Local message contract

The browser enforces the host allowlist. The packaged program checks the Chromium origin or Firefox extension ID and manifest filename again. Native messaging uses length-prefixed JSON on stdin and stdout. The host configuration contains no download data.

| Request | Fields sent to the host | Reply |
| --- | --- | --- |
| Connection check | op = ping | protocol, running |
| Manual link | url, optional launch, op defaults to send | queued indicates delivery for user review |
| Download handoff | op = review, link, optional name, size in bytes, launch and verify | status can be offline, pending, verify, accepted, returned or cancelled |
| Ownership check | holding indicates whether the browser still holds the request | Final handoff status |

Legacy capture requests also use link. An invalid request can return queued = false. Automatic handoff is off by default. Full HTTP(S) URLs can contain temporary tokens. The extension sends no cookies, request headers, POST bodies or local download directory. Pending links are stored locally for review. The desktop starts a download only after confirmation. The engine then contacts the source and any redirect destinations. Created tasks retain their URLs and progress locally until removed.

[Privacy policy](https://farnaherry.github.io/rivulo/privacy.html#en) · [Project website](https://farnaherry.github.io/rivulo/) · [Support](https://github.com/FarnaHerry/rivulo/issues)

## Removal and verification

Disconnect checks the existing host name, stdio type and executable path. It removes matching default values, the corresponding JSON and empty directories. The desktop keeps empty leaf keys until normal exit to support reconnection in the same process. On exit it checks all four leaf keys and deletes only empty keys without children. A later native-host activation can recreate placeholders. A malformed or differently targeted JSON is preserved and reported as a failure. Removing the browser extension and toggling automatic capture are separate actions.

[Microsoft documents persistence of excluded resources](https://learn.microsoft.com/en-us/windows/msix/desktop/flexible-virtualization). The [custom uninstall action](https://learn.microsoft.com/en-us/uwp/schemas/appxpackage/uapmanifestschema/element-desktop6-uninstallactions) targets MSIXVC games. Rivulo does not request that capability. The [Windows App SDK uninstall task proposal](https://github.com/microsoft/WindowsAppSDK/issues/2779) is not a supported deployment contract for this package. [Native messaging on Windows](https://learn.microsoft.com/en-us/microsoft-edge/extensions/developer-guide/native-messaging) requires a registry mapping visible to the browser. A [virtualized HKCU key](https://learn.microsoft.com/en-us/windows/msix/desktop/desktop-to-uwp-behind-the-scenes) would only be visible within the package. Rivulo keeps the files under [package-managed app data](https://learn.microsoft.com/en-us/windows/uwp/get-started/fileio-learning-track).

### Test procedure for a disposable Windows 11 profile

Use an isolated VM with no previous Rivulo registration. Run the checks outside the package from the source root. Record the Windows build, package identity, version, SHA-256 and output for each step. Do not attach real profile paths, account details or live URLs.

1. Run the manifest check against the submitted file. For local installation sign a separate copy with a test certificate matching the Publisher, trust it only in the VM, and install the copy. Run WACK and retain its report.
2. Check the empty baseline before first launch. Launch Rivulo without selecting an installation action. Check for empty placeholders. In Extensions, choose Chrome and Quick install. Load the copied extension in a disposable Chrome for Testing profile. Check its connection with the app running and closed. Send a harmless test URL and ignore it at the desktop prompt. Verify no download starts. For additional coverage, repeat with the store extension, Firefox and Edge.
3. Use the following commands at the corresponding stages. List only the browsers actually configured. The last check expects no keys or manifest directories.

~~~powershell
python -B tests/msix.py --package target/dist-msix/Rivulo-0.1.17-windows-x86_64.msix
python -B tests/msix.py --expect
# After first launch, distinguish empty placeholders from working registrations.
python -B tests/msix.py --allow-empty --expect
# With the installed main window open, use x64 PowerShell and the local WACK installation.
.\tests\msix_dpi.ps1 -Package target/dist-msix/Rivulo-0.1.17-windows-x86_64.msix
python -B tests/msix.py --allow-empty --expect chrome
python -B tests/msix.py --allow-empty --expect chrome firefox edge
# Disconnect, verify no usable registrations, then reconnect in the same process.
python -B tests/msix.py --allow-empty --expect
python -B tests/msix.py --allow-empty --expect chrome
# Choose Disconnect all browsers again, then fully exit Rivulo.
python -B tests/msix.py --expect
~~~

4. Uninstall via Windows Settings. Repeat the empty check and confirm the package and its execution alias are gone. Record this as **disconnect before uninstall**.
5. Reinstall and reconnect Chrome. Quit and uninstall directly, without disconnecting. Confirm that the alias and package are gone. Use `python -B tests/msix.py --removed --expect chrome` to verify a stale Chrome value and absent files. If unused keys remain, record them separately with `--allow-empty`. Reinstall and launch the desktop normally without reconnecting. Verify no active values, fully exit, then run the strict empty check.
6. Reconnect Chrome and repeat direct removal. Run the following recovery from a current portable build. Record its exit code and repeat the empty check. Remove the test certificate and discard the VM.

~~~powershell
$p = Start-Process -FilePath .\Rivulo\rivulo.exe -ArgumentList disconnect-msix -PassThru -Wait
$p.ExitCode
python -B tests/msix.py --expect
~~~

Use the strict check without --allow-empty after cleanup. If it fails, repeat with --allow-empty to identify empty placeholders separately. The private-hive regression test and manifest check do not establish installed-package behavior. Keep reports matched to the specific archive hashes.
