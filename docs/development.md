# 构建与开发

[返回首页](../README.md) · [命令行与 MCP](cli.md) · [扩展打包与商店提交](extension-stores.md)

Rivulo 使用 C++23、[mcpp](https://github.com/mcpp-community/mcpp) 和 HuxerUI。桌面端通过本机 WebSocket 控制独立运行的 aria2-next。框架和引擎均有固定版本，构建时无需相邻仓库。

## 从源码运行

安装 mcpp、Git、Python 3.10+ 和 [GitHub CLI](https://cli.github.com/)。确认 `gh auth status` 显示已登录。打包、生成下载页及运行扩展发行测试需要 Python 3.11+。

从仓库根目录依次执行以下命令。

```sh
python scripts/setup_hui.py
python scripts/fetch_engine.py
mcpp build
mcpp run
```

- [setup_hui.py](../scripts/setup_hui.py) 将固定提交检出到 `.deps/HuxerUI`，可复用相邻仓库的 Git 对象。脚本在私有副本中关闭通用 WiX 分发插件，Windows 安装向导由 HuxerUI 的 CMake 安装器单独构建。
- [fetch_engine.py](../scripts/fetch_engine.py) 按[上游校验清单](../engines/checksums.sha256)下载本机引擎并验证 SHA-256。程序优先检查可执行文件旁的 `engines/`，开发构建也检查仓库根目录的 `engines/`。重新构建不会自动升级引擎。
- Debug 版支持桌面多开，后续实例使用 `debug-2/`、`debug-3/` 等独立状态目录。测试时可设置 `RIVULO_STATE_DIR` 隔离[用户数据](user-guide.md#配置与任务记录)。

## 目录导航

| 路径 | 职责 |
| --- | --- |
| [src/main.cpp](../src/main.cpp) | 桌面、命令行、文件关联和浏览器宿主入口 |
| [src/app](../src/app) | 后台队列、单例、外部请求和系统集成 |
| [src/core](../src/core) | 下载接口、引擎进程和 JSON-RPC |
| [src/storage](../src/storage) | SQLite 任务记录和 JSON 偏好设置 |
| [src/ui](../src/ui) · [resources](../resources) | HuxerUI 界面、图标和翻译 |
| [extension](../extension) | Chromium 系和 Firefox 扩展 |
| [tests](../tests) · [scripts](../scripts) | 集成测试、依赖准备、打包和下载页生成 |

## 测试

```sh
mcpp run -- engine
python tests/engine_smoke.py
node tests/extension.cjs
python -B tests/extension_release.py
```

引擎测试使用本地 HTTP 服务、临时目录和真实引擎。多个构建共存时，在 `engine_smoke.py` 后指定可执行文件路径。Linux 无桌面时使用 `dbus-run-session -- xvfb-run -a python tests/engine_smoke.py`。macOS 桌面用例需传入打包后的 `Rivulo.app/Contents/MacOS/rivulo`。

扩展测试分别检查下载交接和独立版本打包。Linux CI 另用独立的 Chrome for Testing 配置验证浏览器接管。需要手动调试 Chromium 扩展时，先在浏览器中加载 `extension/`，再使用 `python scripts/register_host.py <程序路径> <扩展ID> --browser chrome` 为当前用户注册宿主。浏览器参数也可用 `edge` 或 `chromium`。仅注册已核实的扩展 ID。

## 打包与发布

[桌面工作流](../.github/workflows/desktop.yml) 列出各平台依赖和完整命令。每个平台使用仅含一个目标构建的干净目录。Windows 和 macOS 运行 `mcpp build --release`，Linux 运行 `mcpp build --release --sysroot path:/` 链接系统 GTK。然后运行 `python scripts/package.py`，产物位于 `target/dist/`。

- Windows 安装器需 Visual Studio 2022 或更新版本的 C++ 桌面开发组件、CMake 3.24+ 和 .NET 6 或更高版本运行时。HuxerUI 会验证并恢复 WiX v5 依赖。安装版和便携版使用同一套文件。
  常规构建不签名。SignPath 获批后按 [Code signing policy](code-signing.md) 单独构建 Windows 签名包，发布说明附上政策链接。
- Linux 同时生成两份离线扩展 ZIP。桌面端与扩展版本独立维护，详见[扩展发布指南](extension-stores.md#安装包和发布顺序)。
- 仅升级引擎时执行 `python scripts/fetch_engine.py --update`，核对清单差异、实际版本并重新运行集成测试。每次发行都要提供对应的引擎源码、构建脚本和[第三方许可](../THIRD-PARTY-NOTICES.md)。

正式发布前，核对构建提交，将各平台安装包、便携包、扩展、引擎源码包和 `SHA256SUMS` 上传到 Release 草稿，逐项核对校验值。

[Pages 工作流](../.github/workflows/pages.yml) 从最新正式版生成下载页和签名软件源。签名使用仓库 Secret `RIVULO_REPO_SIGNING_KEY`，对应[仓库公钥](../packaging/rivulo.asc)。若自动发布未触发该工作流，可从 main 手动运行。部署后检查下载链接、校验清单及 APT、DNF 签名。
