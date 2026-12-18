---
name: rivulo-ui
description: 接入 HuxerUI 或修改 Rivulo 窗口、页面、交互和界面状态时使用。
---

# HUI 界面

## 框架准备

1. 运行 `python scripts/setup_hui.py` 准备 [mcpp.toml](../../mcpp.toml) 指向的 `.deps/HuxerUI`。该脚本固定提交，移除构建规则中的 WiX 分发插件。不要修改相邻仓库。
2. 确认实际使用的 HuxerUI 版本，按该版本的 `buildtools/mcpp/README.md` 配置构建，阅读其 `skills/huxerui-app-development/SKILL.md`。生成代码由框架维护。
3. 在 `src/ui/` 编写新的 HUI 界面，保留 `src/main.cpp` 作为组装入口。TinyNext 的旧界面和布局不随下载引擎迁移。

## 任务交互

- 页面通过核心接口发出操作，按任务 ID 展示核心返回的状态。点击暂停后，等待引擎确认再显示已暂停。
- 界面刷新时读取已有状态，不在绘制或组合期间发 RPC、扫描文件或启动下载进程。
- 用应用级 TaskScope 将队列变化投递回 UI 线程。单行进度由任务 ID 对应的 State 接收，筛选和排序只观察列表摘要。
- 外部请求走 `src/app/inbox.cppm` 落盘，窗口确认后才入队。已打开的表单不应被新链接覆盖。
- 实际启动窗口检查首帧、缩放和关闭。修改任务交互时，覆盖等待、成功和失败反馈。
