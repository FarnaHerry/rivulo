# Rivulo

Rivulo 是使用 C++23 和 mcpp 构建的开源桌面下载器。目前是控制台原型，可通过 aria2-next 下载单个 HTTP(S) 文件。图形界面、后台任务队列和跨启动恢复仍在规划中。

## 构建与运行

安装 [mcpp](https://github.com/mcpp-community/mcpp) 后，从仓库根目录构建。无参数运行只打印 `Rivulo`，无需下载引擎。

```sh
mcpp build
mcpp run
```

下载功能需要 Python 3.10+ 和已登录的 [GitHub CLI](https://cli.github.com/) 安装引擎。脚本按 [校验清单](engines/checksums.sha256) 获取本机版本并校验 SHA-256。初次安装后可离线启动引擎。

```sh
python scripts/fetch_engine.py
mcpp run -- engine
mcpp run -- download https://github.com/AnInsomniacy/aria2-next/releases/download/v3.1.5/aria2-next-3.1.5-checksums.sha256 target/example.sha256
```

仅从可信的仓库根目录运行，程序会启动当前目录下的 `engines/aria2-next[.exe]`。下载命令的最后一个参数是新文件路径，已有文件不会覆盖。Windows 默认把引擎状态放在 `%LOCALAPPDATA%\Rivulo\aria2-state`。可用 `RIVULO_STATE_DIR` 指定独立的状态根目录，避免多个进程共用。

## 验证与更新

运行 `python tests/engine_smoke.py` 启动本地 HTTP 服务和真实引擎，检查下载、暂停恢复、取消、移除记录、404 和防覆盖。存在多个构建时，在命令末尾指定可执行文件路径。测试使用临时目录，当前已在 Windows x86_64 上验证。

维护者可用 `python scripts/fetch_engine.py --update` 获取最新正式版并更新校验清单。更新后检查清单差异、运行引擎版本命令和集成测试。普通构建不会自动升级引擎。

## 项目结构

| 路径 | 用途 |
| --- | --- |
| `src/main.cpp` | 控制台入口与单任务验证流程 |
| `src/ui/` | 预留给全新 HuxerUI（HUI）界面 |
| `src/core/` | 下载接口、aria2-next 子进程与 WebSocket JSON-RPC |
| `engines/` | 上游校验清单，二进制文件仅保存在本地 |
| `assets/` | 图标等静态资源 |
| `tests/` | 本地集成测试 |
| `project-skills/` | 按任务组织的开发与验证指南，见 [AGENTS.md](AGENTS.md) |

## 许可证

[MIT](LICENSE) © 2026 FarnaHerry。外部引擎和依赖的来源见 [第三方说明](THIRD-PARTY-NOTICES.md)。
