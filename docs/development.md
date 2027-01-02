# 构建与开发

[返回首页](../README.md) · [命令行与 MCP](cli.md) · [扩展打包与商店提交](https://github.com/FarnaHerry/rivulo-extension/blob/main/docs/extension-stores.md)

Rivulo 使用 C++23、[mcpp](https://github.com/mcpp-community/mcpp) 和 HuxerUI。桌面端通过本机 WebSocket 控制独立运行的 aria2-next。框架和引擎均有固定版本，构建时无需相邻仓库。

## 从源码运行

安装 mcpp、Git、Python 3.10+ 和 [GitHub CLI](https://cli.github.com/)。确认 `gh auth status` 显示已登录。打包、生成下载页及运行发行测试需要 Python 3.11+。

项目通过 `mcpp.toml` 为 Windows 和 Linux 固定 LLVM 23.1.6，为 macOS 固定 LLVM 23.1.3。CI 使用 mcpp 2026.12.24.1。可用 `mcpp toolchain list` 核对项目选中的编译器。

从仓库根目录依次执行以下命令。

```sh
git submodule update --init vendor/rivulo-extension
python scripts/setup_hui.py
python scripts/fetch_engine.py
mcpp build
mcpp run
```

- [setup_hui.py](../scripts/setup_hui.py) 将 [HuxerUI 775ab77](https://github.com/HuxerUI/HuxerUI/tree/775ab771f72b65fd5207bac6029cced299286da1)（v0.10.0 之后的提交）和 Lib-DesktopUpdater 的固定提交检出到 `.deps/`，可复用相邻仓库的 Git 对象。脚本在私有副本中关闭通用 WiX 分发插件，让更新库使用同一套框架。只接入 WiX、macOS ditto 和 AppImage 原生更新流程，通用归档解压入口返回不支持。
- [fetch_engine.py](../scripts/fetch_engine.py) 按[上游校验清单](../engines/checksums.sha256)下载本机引擎并验证 SHA-256。程序优先检查可执行文件旁的 `engines/`，开发构建也检查仓库根目录的 `engines/`。重新构建不会自动升级引擎。
- Linux 通知使用 GTK 已链接的 GIO。默认构建从与 HuxerUI 相同版本的 `xim:glib` 读取头文件。使用 `--sysroot path:/` 时由系统 `pkg-config` 查找 GLib 开发包。
- Debug 版支持桌面多开，后续实例使用 `debug-2/`、`debug-3/` 等独立状态目录。测试时可设置 `RIVULO_STATE_DIR` 隔离[用户数据](user-guide.md#配置与任务记录)。

## 目录导航

| 路径 | 职责 |
| --- | --- |
| [src/main.cpp](../src/main.cpp) | 桌面、命令行、文件关联和浏览器宿主入口 |
| [src/app](../src/app) | 后台队列、单例、外部请求和系统集成 |
| [src/core](../src/core) | 下载接口、引擎进程和 JSON-RPC |
| [src/storage](../src/storage) | SQLite 任务记录和 JSON 偏好设置 |
| [src/ui](../src/ui) · [resources](../resources) | HuxerUI 界面、图标和翻译 |
| [vendor/rivulo-extension](https://github.com/FarnaHerry/rivulo-extension) | 固定版本的浏览器扩展子模块，供离线安装和集成测试使用 |
| [tests](../tests) · [scripts](../scripts) | 集成测试、依赖准备、打包和下载页生成 |

## 测试

```sh
mcpp test
mcpp run -- engine
python tests/engine_smoke.py
python -B tests/release_assets.py
```

引擎测试使用本地 HTTP 服务、临时目录和真实引擎。多个构建共存时，在 `engine_smoke.py` 后指定可执行文件路径。Linux 无桌面时使用 `dbus-run-session -- xvfb-run -a python tests/engine_smoke.py`。macOS 桌面用例需传入打包后的 `Rivulo.app/Contents/MacOS/rivulo`。

Linux 通知回归需要 dbus-python、PyGObject 和 xdotool。在独立 D-Bus 会话和虚拟显示器中运行 `dbus-run-session -- xvfb-run -a -s "-screen 0 1440x900x24" python3 tests/linux_notifications.py <程序路径>`。用例模拟桌面通知服务和托盘宿主，用本地下载验证点击通知后仍可关闭、再次唤回和退出。

Linux CI 使用独立的 Chrome for Testing 配置验证当前桌面端与固定扩展版本的接管流程。需要手动调试 Chromium 扩展时，先在浏览器中加载 `vendor/rivulo-extension/extension/`，再使用 `python scripts/register_host.py <程序路径> <扩展ID> --browser chrome` 为当前用户注册宿主。浏览器参数也可用 `edge` 或 `chromium`。仅注册已核实的扩展 ID。

## 发行文件命名

从 0.1.20 起，GitHub Release 标题用 `Rivulo 0.1.20`，Git 标签用 `v0.1.20`。桌面附件统一为 `Rivulo-<版本>-<系统>-<架构>.<扩展名>`。文件名中的版本取自 `mcpp.toml`，不带 `v`。系统名小写，架构只用 `x86_64` 或 `arm64`。文件格式足以区分用途时不加额外后缀。

| 用途 | 0.1.20 文件名 |
| --- | --- |
| Windows 安装版 | `Rivulo-0.1.20-windows-x86_64.exe` |
| Windows 便携版 | `Rivulo-0.1.20-windows-x86_64.zip` |
| macOS Apple Silicon | `Rivulo-0.1.20-macos-arm64.zip` |
| Linux AppImage | `Rivulo-0.1.20-linux-x86_64.AppImage` |
| Linux 压缩包 | `Rivulo-0.1.20-linux-x86_64.tar.gz` |
| Ubuntu / Debian | `Rivulo-0.1.20-linux-x86_64.deb` |
| Fedora / RPM | `Rivulo-0.1.20-linux-x86_64.rpm` |

- [命名规则](../scripts/release_names.py)供打包、官网和更新清单共用。CI 归档用文件名主体，独立签名流程的归档再加 `-signed`。发布时取归档内的原文件。保留 `aria2-next-<引擎版本>-source.tar.gz` 和 `SHA256SUMS`，不在桌面发行中上传扩展 ZIP 或 MSIX。
- 只规范公开文件名。DEB 和 APT 元数据仍用 `amd64`，RPM 保留原包名、架构和发行号，更新协议仍用 `x64` / `arm64`。SignPath 内部文件名与配置文件保持一致。
- 0.1.19 及更早版本按原文件名解析，不改历史附件。用 `python -B tests/release_assets.py` 和 `python -B tests/updates.py` 核对分界版本及更新签名。

## 打包与发布

[桌面工作流](../.github/workflows/desktop.yml) 列出各平台依赖和完整命令。每个平台使用仅含一个目标构建的干净目录。Windows 和 macOS 运行 `mcpp build --release`，Linux 运行 `mcpp build --release --sysroot path:/` 链接系统 GTK。然后运行 `python scripts/package.py`，产物位于 `target/dist/`。Windows 打包会在 `target/.build/` 和旧版 `target/x86_64-windows-msvc/` 下按 `result.json` 检查目标平台和构建状态。如果同时存在多个匹配的 Release 构建，请用干净的构建目录重新打包。

- Windows 安装器需 Visual Studio 2022 或更新版本的 C++ 桌面开发组件、CMake 3.24+ 和 .NET 6 或更高版本运行时。HuxerUI 会验证并恢复 WiX v5 依赖。仅 MSI 额外包含 `rivulo.msi-install` 标记，防止便携版启动安装器。
- Windows 安装向导复用上游的分步导航、安装选项和诊断界面。交互模式下，同版本提供修复和卸载，检测到旧版本时显示更新选项。Rivulo 保留自己的明暗配色、应用图标、托盘退出提示和强制关闭警示色。
- Windows Setup 在执行 MSI 前按已登记的安装目录检查 `rivulo.exe` 和 `engines\aria2-next.exe`。界面允许取消、重试或请求关闭，强制关闭需单独确认。静默和被动安装只请求正常退出，进程仍在运行时返回错误 32。直接运行 MSI 会绕过这项检查。
  常规构建不签名。SignPath 获批后按 [Code signing policy](code-signing.md) 单独构建 Windows 签名包，发布说明附上政策链接。
- Microsoft Store MSIX 使用 x64 Windows、Windows 11 SDK（含 MakeAppx 和 mt.exe）、Node.js 和 sharp。首次运行 `npm install --prefix target/brand sharp@0.34.5`。运行 `python scripts/setup_hui.py` 后执行 `mcpp build --release --features Lib-DesktopUpdater/store-managed` 和 `python scripts/package_msix.py`，生成未签名包到 `target/dist-msix/`。这个构建保留版本检查，排除普通版安装交接代码，随包提供 Windows 商店版帮助。两种构建共用输出目录，切回普通版打包前须重新执行 `mcpp build --release`。
- 脚本按 50、44、150 像素生成图标，仅为包内的 `rivulo.exe` 副本嵌入 PerMonitorV2 声明。用 `python -B tests/msix.py --package <包路径>` 检查图标、嵌入清单、更新方式和引擎哈希。安装签名副本并打开主窗口后，用 x64 PowerShell 执行 `.\tests\msix_dpi.ps1 -Package <包路径>`，对比 WACK 组件在两个路径的读取结果并校验进程及窗口 DPI。独立探针不能替代完整 WACK。
- 默认标识为 `farna.Rivulo`，Publisher 和发布者显示名须与 Partner Center 一致，版本末段补 `.0`。MSIX 最低版本为 Windows 11 build 22000，保留 `runFullTrust`、`unvirtualizedResources` 和 `rivulo.exe` 别名。仅排除四个 HKCU 宿主键，不排除文件系统目录。宿主 JSON 和离线扩展使用包的 LocalState。修改商店身份时同步检查便携版补清理和外部测试所用的包族名。详见[权限说明、样例与卸载核验](../packaging/msix/review.md)。
- 安装包仍内置离线扩展。独立 ZIP 和商店包由[扩展仓库](https://github.com/FarnaHerry/rivulo-extension)生成。仅在更新随包版本时，在子模块中检出已验证的扩展提交，核对本机协议、资源清单与扩展 ID，并提交更新后的子模块指针。
- 仅升级引擎时执行 `python scripts/fetch_engine.py --update`，核对清单差异、实际版本并重新运行集成测试。每次发行都要提供对应的引擎源码、构建脚本和[第三方许可](../THIRD-PARTY-NOTICES.md)。

正式发布前，核对构建提交，将各平台安装包、便携包、引擎源码包和 `SHA256SUMS` 上传到 Release 草稿，逐项核对校验值。

DEB、RPM 和 Pages 安装脚本共用 [Linux 软件源配置](../scripts/linux_repo.py)。安装包在首次配置时离线检测已有源，用 `/var/lib/rivulo/repo-apt` 或 `repo-dnf` 记录已处理状态和新建文件的校验值。升级时保留用户选择，清除时仅删除未改动的自建文件。打包后运行 `python -B tests/linux_repo.py` 验证实际产物。

[Pages 工作流](../.github/workflows/pages.yml) 从最新正式版生成下载页和签名软件源。签名使用仓库 Secret `RIVULO_REPO_SIGNING_KEY`，对应[仓库公钥](../packaging/rivulo.asc)。若自动发布未触发该工作流，可从 main 手动运行。部署后检查下载链接、校验清单及 APT、DNF 签名。

### 桌面更新签名

Pages 在校验正式版附件后用 [sign_updates.py](../scripts/sign_updates.py) 生成 [update-manifest.json](https://farnaherry.github.io/rivulo/update-manifest.json)。OpenSSL 3 使用独立的 Ed25519 私钥（Actions Secret `RIVULO_UPDATE_SIGNING_KEY`，PEM 格式）签署版本、平台、架构、包格式、摘要和字节数。公钥不匹配或校验失败会阻止部署。可运行 `python -B tests/updates.py` 用临时密钥验证流程。

[客户端](../src/ui/updates.cppm) 从 mcpp 读取版本并固定[更新公钥](../packaging/update-key.txt)。仅访问项目 Pages 主机，拒绝降级。轮换密钥前须先发布同时信任新旧公钥的过渡版本。此签名独立于 Windows Authenticode、macOS 公证和 Linux 软件源签名。
