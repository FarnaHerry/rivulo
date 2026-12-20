---
name: rivulo-test
description: 修改 Rivulo 的 mcpp 配置、工具链、依赖、测试或验证任何仓库改动时使用。
---

# 构建与测试

从仓库根运行 [最低验证命令](../../AGENTS.md#最低验证命令)。先检查 [mcpp.toml](../../mcpp.toml) 和 `mcpp --version`，避免依赖机器上碰巧可用的编译器。

## 判断结果

1. 首次构建前执行 `python scripts/setup_hui.py`，`mcpp build` 构建 `rivulo` 和 HUI 资源。首次构建可能需要获取工具链。
2. `mcpp run` 应打开 Rivulo 窗口，检查首帧并关闭窗口，退出码应为 0。自动化验证时同时设置临时的 `RIVULO_STATE_DIR` 和 `RIVULO_UI_SMOKE=1`，窗口挂载约 1.8 秒后自行退出。
3. 涉及测试时执行 `mcpp test`。出现 `no tests found in tests/` 表示没有发现用例，即使退出码为 0 也不能报告测试通过。
4. 用 `git status --short` 核对新增文件。`git diff --check` 不覆盖未跟踪文件，暂存后再检查索引。

## 依赖改动

- 构建应能在没有相邻仓库的环境中完成。不要把本机绝对路径或 `target/`、`.mcpp/` 里的文件写入项目配置。
- 首次启用本地依赖时，在 README 写明获取来源和相对路径，并从干净检出验证。构建成功后仍需单独验证受影响的界面或引擎行为。

## 桌面回归

- 分别在独立构建目录运行 Debug 和 Release。每次用临时状态目录启动两个桌面进程，检查 Debug 的第二个数据库和 Release 的窗口唤回。验证轻量模式时用本地测试源，关闭到托盘后再启动 Release，核对进度与最终文件。
- Windows 分开检查任务栏最小化、关闭到托盘、轻量模式恢复及禁用托盘后退出。Linux 打包在 Xvfb 中使用 xprop 检查窗口标识和图标。
- 修改引擎管理时用 test_engine_monitor 验证空闲查看、启动、活动时保护、暂停后重启和断点续传。用 RIVULO_UI_SMOKE=monitor 检查监控页挂载。
- 修改协议设置时用本地私有种子和 Web Seed 验证 BT 任务选项持久化，ED2K 配置测试不依赖公网节点。
- 用 test_system_open 验证本地种子、文件 URI、磁力和 ED2K 待确认记录及无效输入。测试使用隔离状态目录，不更改个人默认应用。验证各类型独立显示、系统返回刷新和查询失败提示。
- 浏览器测试使用原生消息的模拟输入，不改本机注册表或浏览器配置。本地运行 `node tests/extension.cjs`，覆盖连续点击、跳过、网站规则和 Firefox 退回。Firefox 暂停后可同时返回 interrupted 和 paused，测试可续传源及宿主缺失。打包时核对 Chromium 与 Firefox 清单及各图标文件。
- Linux CI 的 tests/browser_smoke.cjs 在临时 HOME 和独立 Chrome for Testing 配置中使用本地 HTTP 服务及真实原生宿主，模拟桌面接收、关闭取消或显式退回。验证页面资源扫描去重、只发送选中链接，直链确认前零请求、零下载记录，兜底仅清理被扩展取消的记录。检测弹窗、暂停、取消、继续、关闭接管、网站排除、单次跳过和手动发送。

- 单独打包离线扩展用 `python scripts/package.py --extensions`，商店材料用 `python scripts/package.py --store`，按 docs/extension-stores.md 核对权限、签名 ID、隐私页和 ZIP 文件。用 test_inbox 分别验证离线版和商店版来源，并拒绝近似 ID。批准前不要宣称已上架。

## 发行验证

- Windows 通过 packaging/windows/CMakeLists.txt 调用固定 HuxerUI 的 huxerui_add_windows_installer。保留项目 ID 和升级 GUID，验证安装、启动、卸载及安装内容与 ZIP 一致。不要启用 mcpp 的通用安装界面。
- 桌面版本只同步 mcpp.toml、关于和 MCP。两份扩展清单各自维护版本，仅在对应扩展内容变化时递增。仅升级桌面端时不改扩展版本，不重复提交商店。协议保持兼容时不改 protocol。
- Linux 构建同时产出扩展 ZIP。用各自清单的版本核对文件名和 Pages 展示，运行 `python -B tests/extension_release.py` 验证不同版本组合。新发行文件的 x86 架构统一写 x86_64，保留 dpkg 与 APT 的原生架构字段和历史文件名兼容。

- 以 `.github/workflows/desktop.yml` 为准，在各目标系统构建和运行 `scripts/package.py`。从发布目录之外启动程序，检查引擎校验值、版本和窗口生命周期。Windows 静默安装测试仅在 GitHub 托管的临时运行器执行。
- 发布时核对构建提交、资产清单和 SHA-256。引擎为独立程序，附对应上游源码和许可。Pages 的 DEB 和 RPM 应与 Release 逐字节一致。
- Pages 使用 scripts/publish_pages.py 从正式版重建。单独验证 APT 的 InRelease、DNF 的 repomd.xml.asc 和签名 RPM 副本。用隔离的缓存和密钥环测试，禁止记录私钥或放入 Pages 产物。仓库可用 workflow_dispatch 从 main 重建。

## 引擎集成验证

1. 从仓库根运行 `python scripts/fetch_engine.py`，按 `engines/checksums.sha256` 校验。仅在升级时加 `--update`，核对清单与上游发布产物。
2. `mcpp run -- engine` 应显示引擎版本并退出。确认本次子进程已退出，不要结束其他应用的同名进程。
3. 构建后运行 `python tests/engine_smoke.py`。多个构建共存时显式传入目标可执行文件路径。这个 Python 测试套件独立于 `mcpp test`。
4. 桌面配置用例通过 `RIVULO_UI_SMOKE=settings` 挂载设置页，验证 JSON 首次写入、BT 和 ED2K 默认值与范围、旧库迁移、损坏备份和新版本保护。Linux 没有 DISPLAY 时使用 `dbus-run-session -- xvfb-run -a python tests/engine_smoke.py` 避免跳过。
5. macOS 通知组件需要应用包。解压 `scripts/package.py` 生成的 ZIP，将 `Rivulo.app/Contents/MacOS/rivulo` 路径传给测试脚本，裸二进制仅运行非桌面用例。
