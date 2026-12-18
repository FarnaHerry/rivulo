---
name: rivulo-ui
description: 接入 HuxerUI 或修改 Rivulo 窗口、页面、交互和界面状态时使用。
---

# HUI 界面

## 首次接入

1. 查看 [mcpp.toml](../../mcpp.toml) 中预留的 `huxerui` 依赖。默认开发路径是 `../HuxerUI`，仅在实现首个窗口时启用。
2. 确认实际使用的 HuxerUI 版本，按该版本的 `buildtools/mcpp/README.md` 配置构建，阅读其 `skills/huxerui-app-development/SKILL.md`。生成代码由框架维护。
3. 在 `src/ui/` 编写新的 HUI 界面，保留 `src/main.cpp` 作为组装入口。TinyNext 的旧界面和布局不随下载引擎迁移。

## 任务交互

- 页面通过核心接口发出操作，按任务 ID 展示核心返回的状态。点击暂停后，等待引擎确认再显示已暂停。
- 界面刷新时读取已有状态，不在绘制或组合期间发 RPC、扫描文件或启动下载进程。
- 实际启动窗口检查首帧、缩放和关闭。修改任务交互时，覆盖等待、成功和失败反馈。
