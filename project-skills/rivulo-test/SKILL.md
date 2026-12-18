---
name: rivulo-test
description: 修改 Rivulo 的 mcpp 配置、工具链、依赖、测试或验证任何仓库改动时使用。
---

# 构建与测试

从仓库根运行 [最低验证命令](../../AGENTS.md#最低验证命令)。先检查 [mcpp.toml](../../mcpp.toml) 和 `mcpp --version`，避免依赖机器上碰巧可用的编译器。

## 判断结果

1. `mcpp build` 应从 `src/main.cpp` 推断出可执行目标 `rivulo`。首次构建可能需要获取工具链。
2. `mcpp run` 应打印一行 `Rivulo` 并以 0 退出。首次切换到窗口入口时，同步替换这条检查。
3. 涉及测试时执行 `mcpp test`。出现 `no tests found in tests/` 表示没有发现用例，即使退出码为 0 也不能报告测试通过。
4. 用 `git status --short` 核对新增文件。`git diff --check` 不覆盖未跟踪文件，暂存后再检查索引。

## 依赖改动

- 当前控制台构建应能在没有相邻仓库的环境中完成。不要把本机绝对路径或 `target/`、`.mcpp/` 里的文件写入项目配置。
- 首次启用本地依赖时，在 README 写明获取来源和相对路径，并从干净检出验证。构建成功后仍需单独验证受影响的界面或引擎行为。
