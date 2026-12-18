# Rivulo

Rivulo 是一个使用 C++23 和 mcpp 构建的开源桌面下载器项目。目前处于初始化阶段，运行后只在控制台打印 `Rivulo`，尚未接入图形界面和下载引擎。

## 构建与运行

安装 [mcpp](https://github.com/mcpp-community/mcpp) 后，在仓库根目录执行以下命令。工具链由 [mcpp.toml](mcpp.toml) 指定。

```sh
mcpp build
mcpp run
```

当前构建无需克隆 HuxerUI 或 TinyNext。

## 项目结构

| 路径 | 用途 |
| --- | --- |
| `src/main.cpp` | 当前控制台入口 |
| `src/ui/` | 预留给全新 HuxerUI（HUI）界面 |
| `src/core/` | 预留给来自 TinyNext 的下载引擎接口和 aria2-next 实现，与界面独立 |
| `assets/` | 图标等静态资源 |
| `tests/` | 测试用例，目前为空 |
| `project-skills/` | 按任务组织的开发与验证指南，见 [AGENTS.md](AGENTS.md) |

## 许可证

[MIT](LICENSE) © 2026 FarnaHerry
