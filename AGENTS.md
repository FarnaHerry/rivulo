# Rivulo AI 开发规范

阅读、修改或评审代码前先读本文件，再按任务读取下面的项目技能。
项目技能放在纳入版本控制的 `project-skills/` 下，不依赖工具自动发现。
只加载当前任务需要的 SKILL.md 和相关引用。

Rivulo 是用 C++23 和 mcpp 构建的 MIT 开源桌面下载器。先看 [README.md](README.md) 确认已实现范围。
界面使用 HuxerUI，下载核心沿用 TinyNext 的接口设计并通过 WebSocket 控制 aria2-next。

## 按任务必读

开始工作和任务范围变化时重新匹配。涉及多个领域时，读取各相关技能。路径均相对仓库根。

| 任务/触及范围 | 必须先读 |
| --- | --- |
| 任何修改后的构建与验证、mcpp 配置、工具链、依赖和测试 | [rivulo-test](project-skills/rivulo-test/SKILL.md) |
| HuxerUI 接入、窗口、页面、交互和界面状态 | [rivulo-ui](project-skills/rivulo-ui/SKILL.md) |
| 下载任务、引擎接口、TinyNext 代码迁移和 aria2-next 进程 | [rivulo-core](project-skills/rivulo-core/SKILL.md) |

## 全局底线

- 修改前检查 `git status`，保留已有改动。未经用户明确授权，不提交、推送、打标签或发布。
- 以 `mcpp.toml` 和实际源码为准。保留控制台命令，首次构建前运行 `python scripts/setup_hui.py`。
- `src/core/` 独立于 HUI，`src/ui/` 通过下载接口访问任务。网络、磁盘和进程等待放在界面线程之外。
- 移除任务与删除本地文件分开处理。失败、重试或退出时保留用户文件和可恢复的下载进度。
- 公开仓库不提交凭据、真实下载地址中的令牌、个人会话或本地构建产物。引入第三方代码时保留许可和版权声明。
- 修改后执行最低验证，按任务补充检查。说明实际结果和未覆盖范围，不把占位目录或规划写成已完成功能。

## 最低验证命令

从仓库根目录执行，PowerShell 和常用 Unix shell 通用。

```sh
mcpp build
mcpp run
git diff --check
```

已暂存改动另跑 `git diff --cached --check`。测试与运行结果的判定见 [构建与测试](project-skills/rivulo-test/SKILL.md)。

## 规范维护

- 根 `AGENTS.md` 最多 **150 行、6,000 字符**，同时满足两项。计入空行、空白和换行，字符按 LF 统计。
- 每个 `project-skills/*/SKILL.md` 最多 **100 行**，包含文件头和空行。修改规范时核对限额，超限先合并重复内容或外移细节。
- 根文件只保留项目方向、任务索引和全局约束。`CLAUDE.md` 只引用本文件。具体步骤写入对应技能，长篇资料放在技能的 `references/` 或 `docs/` 并按需链接。
- 实现范围、构建或运行方式变化时同步更新 `README.md` 和相关技能。区分已验证行为、计划和仍待决定的事项。
