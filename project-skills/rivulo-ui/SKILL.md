---
name: rivulo-ui
description: 接入 HuxerUI 或修改 Rivulo 窗口、页面、交互和界面状态时使用。
---

# HUI 界面

## 框架准备

1. 运行 `python scripts/setup_hui.py` 准备 [mcpp.toml](../../mcpp.toml) 指向的 `.deps/HuxerUI`。该脚本固定提交，移除 mcpp 的通用 WiX 分发插件。Windows 向导使用框架的 CMake 安装器和多语言模板。不要修改相邻仓库。
2. 确认实际使用的 HuxerUI 版本，按该版本的 `buildtools/mcpp/README.md` 配置构建，阅读其 `skills/huxerui-app-development/SKILL.md`。生成代码由框架维护。
3. 在 `src/ui/` 编写新的 HUI 界面，保留 `src/main.cpp` 作为组装入口。TinyNext 的旧界面和布局不随下载引擎迁移。

## 资源

- `assets/rivulo.png` 是透明主图标。更换时运行 `npm install --prefix target/brand sharp@0.34.5` 和 `node scripts/render_brand.cjs`，同步 ICO、HUI 和浏览器图标。普通构建直接使用仓库中的产物。
- 中英文资源位于 `resources/strings/`。检查窗口、弹窗、托盘和通知的语言一致性，以及设置重启恢复。浏览器扩展文案由 `extension/_locales/` 管理。

## 任务交互

- 桌面窗口用 `WindowChromeMode::Custom` 和 `WindowTitleBar`，保留平台窗口控制区。仅设置页通过 `UseThemeAction` 切换主题，从当前交互位置启动圆形过渡，遵守减少动态效果偏好。
- 任务列表、设置和弹窗共用 `UseScrollRail()`，留白放在滚动内容内，防止滑块遮挡控件。取消、Esc 和点击遮罩都要验证。动作按钮使用 OnClick，切换控件才使用 OnChanged。
- 轻量模式关闭原生窗口，用应用级句柄和任务保留托盘、队列、通知及草稿。验证从托盘和二次启动恢复，确保普通关闭仍能退出。
- Firefox 用 `manifest.firefox.json` 及 `allowed_extensions`，Chromium 用 `manifest.json` 及 `allowed_origins`。安装仅由用户点击触发。
- 任务草稿与默认设置分开。偏好通过 `DownloadService` 在后台读写，新建下载使用 `Dialog`，托盘新建不会覆盖已有草稿。检查跟随系统、重启恢复和最小窗口下的滚动。
- 浏览器选择器带图标，每个 Select 选项根视图需要语义标签。快速安装只在用户点击后准备宿主和扩展，在界面线程复制路径，再由后台打开管理页。保留用户在浏览器内确认的步骤。
- 设置按常规、下载、网络、BT、ED2K、关于分页。浏览器扩展独立在侧栏设置上方。引擎监控页仅在可见时轮询，退出时取消轮询。
- 排序菜单保留固定箭头列，重复点击当前项反转方向。排序使用任务摘要，添加时间以 SQLite 自增 ID 为序。按大小排序将未知大小放在最后，大小更新时重新排序。批量操作与托盘共用队列状态判断。检查最小窗口的图标栏和展开时的菜单锚点。
- 页面通过核心接口发出操作，按任务 ID 展示核心返回的状态。点击暂停后，等待引擎确认再显示已暂停。
- 卡片只使用一排操作图标，检查各状态首尾动作、窄窗口进度和中英文提示。详情显示保存位置，隐藏链接凭据与查询参数。打开和定位由后台工作线程处理。
- 每次打开移除弹窗都清空删除文件复选框。取消、Esc、点击遮罩不提交操作，勾选后明确提示永久删除。
- 界面刷新时读取已有状态，不在绘制或组合期间发 RPC、扫描文件或启动下载进程。
- 用应用级 TaskScope 将队列变化投递回 UI 线程。单行进度由任务 ID 对应的 State 接收，筛选和排序只观察列表摘要。
- 外部请求走 `src/app/inbox.cppm` 落盘，窗口确认后才入队。已打开的表单不应被新链接覆盖。
- 区分持久手动链接和浏览器临时接管。接管使用独立原生窗口和草稿，保持主窗口状态，锁定原链接并仅显示域名、文件名和已知大小。「取消」置于「用浏览器下载」左侧，等同关窗和 Esc，只有「用浏览器下载」才交还浏览器，确认时按请求文件匹配。修改扩展资源时同步两份 manifest、语言包和 desktop.cppm 的复制清单。
- 实际启动窗口检查首帧、缩放和关闭。修改任务交互时，覆盖等待、成功和失败反馈。
