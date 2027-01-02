---
name: rivulo-test
description: 构建与验证 Rivulo，检查依赖、平台回归、扩展打包、正式发行和 Pages 软件源时使用。
---

# 构建与测试

## 基础检查

- 从仓库根核对 [mcpp.toml](../../mcpp.toml) 和 `mcpp --version`，执行[最低验证命令](../../AGENTS.md#最低验证命令)。用 `git status --short` 检查未跟踪文件，`git diff --check` 不覆盖它们。
- 升级 LLVM 时同步核对两个 Windows 构建流程和 Linux、macOS 的 mcpp 版本，更新 CI 缓存键。核对构建日志中实际解析的 LLVM 版本。
- 新依赖在[开发文档](../../docs/development.md)写明来源和相对路径，用干净检出验证。构建不得依赖相邻仓库、本机绝对路径或旧的 `target/`、`.mcpp/` 缓存。
- 涉及测试时执行 `mcpp test`。以下 Python 和 Node 测试需单独运行。使用隔离目录和可控测试源，不改个人下载目录、默认应用、注册表或浏览器配置。报告失败和跳过的用例。

## 核心与存储回归

运行 `python tests/engine_smoke.py`。仅有一个构建时可自动定位程序。多个构建或只跑单项时，首个参数传可执行文件路径，例如 `python tests/engine_smoke.py <程序路径> EngineTest.test_inbox`。

| 改动范围 | 重点用例与检查 |
| --- | --- |
| 队列与引擎 | `test_background_queue`、`test_restart_and_history`、`test_batch_controls`、`test_engine_monitor`。检查暂停恢复、活动任务保护和引擎重启 |
| 删除与保留 | `test_remove_keeps_file` 和 `test_forget_*`。覆盖仅移除记录、文件被替换、同目录无关文件和验证失败 |
| 配置迁移 | `test_desktop_preferences_upgrade`、`test_desktop_settings` 检查首次写入、两种旧偏好和重启读取。`mcpp test settings_repository` 无窗口验证损坏备份和未知版本保护 |
| 协议与任务选项 | `test_options_and_mirror`、`test_private_torrent`。用私有种子和本地 Web Seed 复测冷启动，45 秒包含进程启动、BT 初始化和下载。任何 RPC 报错立即失败。ED2K 选项测试不依赖公网节点 |
| 外部请求 | `test_system_open` 同时提交本地种子、文件 URI、磁力与 ED2K，检查四条待确认记录和零自动下载。`test_inbox` 验证 CLI、MCP、扩展来源和收件箱记录 |

升级引擎时才运行 `python scripts/fetch_engine.py --update`，对照上游发布物核对 `engines/checksums.sha256`。用 `mcpp run -- engine` 检查版本和正常退出。若 Windows 上只显示启动路径，按 [package.py](../../scripts/package.py) 的 `verify` 直接捕获可执行文件的 `engine` 输出，核对实际版本。

## 桌面回归

- `mcpp test task_list` 验证文件分类、BT 输出目录、筛选、排序、分页边界、跳转输入、计数、批量按钮及更新前的任务和弹窗检查。`test_desktop_task_history` 验证载入 1,200 条历史记录后能退出且不改写记录。交互检查还需覆盖搜索、切换分类、反转排序、回车跳页、失焦恢复及每页条数保存。
- Windows 引擎测试仅为 `test_desktop_task_history` 保留可见启动，配置和关联测试用 `SW_HIDE`。另用普通启动检查主窗及浏览器确认窗首帧、托盘唤回，确认无系统标题栏闪现。
- 检查首帧、缩放、最小窗口和关闭。自动启动约 1.8 秒后应以 0 退出。将 `RIVULO_UI_SMOKE` 设为 `settings` 或 `monitor` 可直接检查对应页面挂载。
- 在 920 宽度两侧检查侧栏相邻切换、跨组切换和中途反向点击。高亮应连续滑到最后点击的入口，重选和缩放时保持对齐。检查保存的首页及减少动态效果模式。
- 调整主窗口和浏览器下载确认窗大小，检查外框四角无黑边。最大化和全屏时应为直角，还原或从轻量模式唤回后应恢复圆角。
- Linux 在 Wayland 下用默认主题和 Breeze 明暗主题分别检查 1 倍、2 倍缩放。使用纯色桌面，确认圆弧外的四角与桌面同色，避免 GTK 窗口阴影残留。
- 修改单例或托盘时分别验证 Debug 和 Release，每次对同一临时状态目录启动两次。Debug 应分开存储，Release 应唤回原窗口。轻量模式下验证后台传输、窗口恢复和最终文件。
- Windows 分开测任务栏最小化、关闭收至托盘、禁用后退出。修改文件关联界面时，另测逐项状态、返回窗口后的刷新及查询失败。
- Linux 无桌面时用 `dbus-run-session -- xvfb-run -a python tests/engine_smoke.py` 避免跳过窗口用例。打包时设置 `GDK_BACKEND=x11` 并安装 `xprop`，检查 `WM_CLASS` 与 `_NET_WM_ICON`。Wayland 需另测。
- Linux 通知与托盘用 `dbus-run-session -- xvfb-run -a -s "-screen 0 1440x900x24" python3 tests/linux_notifications.py <程序路径>`，需 dbus-python、PyGObject 和 xdotool。检查普通与轻量模式下点击通知、再次关闭、托盘唤回和退出。
- `mcpp test desktop_paths` 验证定位目标与缺失文件的父目录。Linux 分别在 Wayland 和 X11 测试含空格、中文、`#` 和 `%` 的路径。确认取消 Portal 请求后没有再次打开文件管理器。
- macOS 桌面用例需要应用包。解压发行 ZIP，传入 `Rivulo.app/Contents/MacOS/rivulo` 的路径。

## 浏览器扩展

- `mcpp test browser_store` 检查 Chrome、Edge、Chromium 和 Firefox 的商店链接。分别用 `RIVULO_UI_SMOKE=edge` 和 `RIVULO_UI_SMOKE=firefox` 检查扩展页挂载。用 `test_inbox` 验证商店扩展来源、本机消息与近似 ID 拒绝行为。用 `mcpp test browser_review` 检查手动发送的独立弹窗队列、连续取消、接管过期和 CLI 请求隔离。
- 先运行 `git submodule update --init vendor/rivulo-extension`。Linux CI 使用子模块的 `tests/browser_smoke.cjs`、隔离的 Chrome for Testing 和本次编译的原生宿主，验证嗅探、接管、取消和退回。
- 扩展单测、商店包和独立发布在[扩展仓库](https://github.com/FarnaHerry/rivulo-extension)执行。运行 `python -B tests/release_assets.py` 检查新版桌面附件和旧版下载页的兼容性。

## 发行验证

- 使用 OpenSSL 3 运行 `python -B tests/updates.py`。Pages 用独立的 `RIVULO_UPDATE_SIGNING_KEY` 为 Windows Setup、macOS 应用 ZIP 和 AppImage 生成签名，按[桌面更新签名](../../docs/development.md#桌面更新签名)核对公钥和线上清单。

- 打包及 Pages 脚本使用 Python 3.11+。桌面版本核对 [mcpp.toml](../../mcpp.toml)、关于页和 MCP。按 [Desktop 工作流](../../.github/workflows/desktop.yml) 在各目标系统构建并执行 `python scripts/package.py`。从发行目录外启动，检查引擎、扩展和窗口生命周期。
- Windows 使用 [HuxerUI 安装向导](../../packaging/windows/CMakeLists.txt)，保留项目 ID 和升级 GUID。仅在 GitHub 托管的临时运行器静默安装、核对 ZIP 内容、启动和卸载。
- Windows 安装包的名称和发布者均为 `Rivulo`。运行 `mcpp test windows_shortcuts` 检查通知快捷方式名称、旧链接迁移及同名文件保护。保留通知 ID 和 Native Messaging 宿主名。
- 变更 Windows 打包时核对[签名策略](../../docs/code-signing.md)。普通打包后运行 `python -B tests/windows_signing.py` 检查进程列表、安装目录、桌面快捷方式默认值、中英文向导资源、关闭策略、签名 XML、WiX 引擎和未签名文件拒绝流程。正式签名须单独审批。
- Store MSIX 用 Windows 11 SDK、Node.js 和 `npm install --prefix target/brand sharp@0.34.5`。运行 `mcpp build --release --features Lib-DesktopUpdater/store-managed` 后执行 `python scripts/package_msix.py`。切回普通包须重新构建默认 Release。核对 Partner Center 标识，运行 `mcpp test windows_hosts` 和 `python -B tests/msix.py --package <包路径>` 检查更新方式、引擎、图标、DPI 和排除项。
- 按[核验步骤](../../packaging/msix/review.md)实测签名副本，按哈希保存 WACK XML 和 DPI 跟踪文件。主窗口打开时运行 `.\tests\msix_dpi.ps1 -Package <包路径>`。直接卸载后用 `--removed --expect chrome` 核对残余映射和文件移除情况，另测重装启动、便携版补清理、同进程断开重连。桌面运行时可用 `--allow-empty`，断开并正常退出及补清理后须严格检查。
- 桌面安装包保留固定版本的离线扩展，发行附件不再上传扩展 ZIP。0.1.20 起按[发行文件命名](../../docs/development.md#发行文件命名)统一使用 `x86_64` 或 `arm64`。Windows 安装版与便携版仅以 `.exe`、`.zip` 区分。CI 校验产物清单，保留原生包和更新协议字段以及旧版文件名。
- Linux 打包后用 `python -B tests/linux_repo.py` 对比 DEB、RPM 和 Pages 脚本的公钥及源配置，验证重复安装、冲突、停用和清理。用临时根目录复测旧包升级，隔离 APT 和 DNF 缓存及密钥环。
- 发布前核对构建提交、附件清单、SHA-256、引擎对应源码与许可。用 [publish_pages.py](../../scripts/publish_pages.py) 的 `verify` 校验发行目录，0.1.6 及更早桌面版仍需核对两份扩展 ZIP。
- 官网变更运行 `python -B tests/release_assets.py`，核对中英文下载链接一致。部署后匿名访问英文首页和双语支持页，确认问题反馈入口可用。
- [Pages 工作流](../../.github/workflows/pages.yml) 从最新正式版重建，也可从 main 手动触发。公开下载的 DEB、RPM 与 Release 逐字节一致，DNF 软件源另用签名副本。用隔离缓存和密钥环验证 `InRelease`、`repomd.xml.asc`、RPM 与校验清单签名。私钥不得进入日志或站点。
