# Rivulo AI 开发规范

Rivulo 是 MIT 开源桌面下载器，使用 C++23、mcpp 和 HuxerUI，通过本机 WebSocket 控制独立的 aria2-next 进程。
先看 [README.md](README.md) 确认功能范围，构建配置和实际行为以 [mcpp.toml](mcpp.toml) 和源码为准。

## 按任务必读

阅读、修改或评审代码前，按下表读取仓库内的相关指南。任务跨领域或范围变化时补读对应项。

| 任务/触及范围 | 必须先读 |
| --- | --- |
| 任何改动的验证、构建、工具链、依赖和 CI | [rivulo-test](project-skills/rivulo-test/SKILL.md) |
| HuxerUI、窗口、托盘、页面交互、图标和多语言 | [rivulo-ui](project-skills/rivulo-ui/SKILL.md) |
| 下载队列、引擎、TinyNext 迁移、存储、单例、文件关联、CLI 和 MCP | [rivulo-core](project-skills/rivulo-core/SKILL.md) |
| 浏览器扩展、本机通信、下载接管与确认 | [请求处理](project-skills/rivulo-core/SKILL.md) · [安装与交互](project-skills/rivulo-ui/SKILL.md) |
| 打包、GitHub Release、Pages 和 Linux 软件源 | [发行验证](project-skills/rivulo-test/SKILL.md#发行验证) |
| 扩展版本、离线包和商店提交 | [扩展发布指南](https://github.com/FarnaHerry/rivulo-extension/blob/main/docs/extension-stores.md#安装包和发布顺序) |

## 全局底线

- 修改前检查 `git status`，保留已有改动。未经用户明确授权，不提交、推送、打标签或发布。
- `src/core/` 独立于 HuxerUI。界面通过 `DownloadService` 操作队列，网络、磁盘和进程等待放在界面线程之外。保留控制台入口。
- 桌面偏好存入 `settings.json`，任务与进度存入 `rivulo.db`。移除记录默认保留文件，只有用户明确勾选才删除。失败、重试和退出时保留可恢复的进度。
- 浏览器、系统关联、`rivulo add` 和 MCP 提交的请求须经用户确认才下载。
- 桌面端和扩展独立发版。扩展源码、测试与商店包由 [rivulo-extension](https://github.com/FarnaHerry/rivulo-extension) 维护。桌面端固定子模块提交，只有更新随包离线版时才调整。
- 公开仓库不提交凭据、真实下载地址中的令牌、个人会话或本地构建产物。引入第三方代码时保留许可和版权声明。

## 最低验证命令

从仓库根执行。首次检出后运行 `git submodule update --init vendor/rivulo-extension`，构建前运行 `python scripts/setup_hui.py` 和 `python scripts/fetch_engine.py`。
自动启动检查使用临时目录作为 `RIVULO_STATE_DIR`，并设置 `RIVULO_UI_SMOKE=1` 让窗口自行退出。

```sh
mcpp build
mcpp run
git diff --check
```

已暂存改动另跑 `git diff --cached --check`。按[构建与测试](project-skills/rivulo-test/SKILL.md)补充受影响的用例，说明实际结果及未验证范围。`mcpp test` 未发现用例时不能算通过。

## 规范维护

- 根文件只保留项目方向、任务索引和全局规则。`CLAUDE.md` 只引用本文件。具体步骤写入对应技能，长篇资料放在技能的 `references/` 或仓库的 `docs/`。
- 修改后核对限额。根 `AGENTS.md` 最多 **150 行、6,000 字符**，每个 `project-skills/*/SKILL.md` 最多 **100 行**。按 LF 统计，计入文件头、空行、空白和换行。
- 功能、构建或运行方式变化时同步更新 `README.md` 和相关技能，区分已验证行为与计划。
