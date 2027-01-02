---
name: rivulo-ui
description: 接入 HuxerUI 或修改窗口、托盘、页面交互、扩展安装及界面资源时使用。
---

# HuxerUI 界面

## 框架与资源

- 按[首次构建步骤](../../AGENTS.md#最低验证命令)准备 `.deps/HuxerUI`。以固定提交的 `buildtools/mcpp/README.md` 和 `skills/huxerui-app-development/SKILL.md` 为准，不改相邻仓库或生成代码。
- [src/main.cpp](../../src/main.cpp) 负责启动，[src/ui/app.cppm](../../src/ui/app.cppm) 负责窗口、页面和状态。桌面和安装向导共用 [theme.h](../../src/ui/theme.h) 的明暗配色。桌面文案放在 `resources/strings/` 和 `resources/strings-zh/`，同步中英文。扩展文案和图标在[扩展仓库](https://github.com/FarnaHerry/rivulo-extension)维护。
- 更换主图标时，先更新透明的 `assets/rivulo.png`，再运行 `npm install --prefix target/brand sharp@0.34.5` 和 `node scripts/render_brand.cjs`，同步 ICO、桌面和下载页图标。关于页优先使用本地项目标志，缺省用适配明暗主题的 GitHub 图标。

## 窗口与生命周期

- 「关于」页通过 [updates.cppm](../../src/ui/updates.cppm) 调用 DesktopUpdater。使用应用级任务，自动检查遵守偏好并跳过 UI 冒烟模式。下载和安装分别确认，交接前复查活动任务、排队任务和下载弹窗。浏览器确认窗关闭后仍保留句柄，须用 `IsOpen()` 判断。便携版和包管理器安装不原地替换。

- 使用 `WindowChromeMode::Custom` 和 `WindowTitleBar`，保留平台窗口控制区。Linux 在 GTK 初始化前设置程序名 `rivulo`，与窗口图标名、[桌面启动项](../../packaging/rivulo.desktop)及 hicolor 图标保持一致。
- 主窗口和浏览器下载确认窗通过 `WindowContent` 共用[原生窗口裁剪](../../src/ui/window_frame.cpp)。外框四角半径为 14 个逻辑像素，最大化或全屏时取消圆角。
- Windows 自绘窗口通过 [FirstFrame](../../packaging/windows/first_frame.h) 在首次提交画面后解除 DWM 隐藏。升级 HuxerUI 时核对 `setup_hui.py` 的 Win32 创建、绘制和超时回调。保留正常激活和托盘恢复流程。
- [Windows 安装向导](../../packaging/windows/installer.cpp.in)沿用 HuxerUI 的单栏布局、安装会话与翻译，使用 Rivulo 的不透明主题、标题栏和图标。更新框架后核对两份 WiX 模板、提示按钮、托盘退出说明和实际窗口。强制关闭需单独确认。
- 系统最小化保留任务栏入口。仅主窗口关闭时按 `closeToTray` 收至可用托盘，否则退出。普通模式隐藏窗口，轻量模式释放窗口并在唤回时重建。托盘、通知、队列和草稿由应用保留。
- 下载结果按任务状态变化判断，跳过历史恢复和重复状态。前台用 Toast，后台尊重通知开关。Windows Win32 在启动前注册 HuxerUI 通知身份，macOS 按设置请求授权。Linux 用应用级 GIO 代理异步发送 D-Bus 通知，仅将本实例通知的默认动作投递到 UI 线程，复用托盘恢复流程。系统通知只包含结果和文件名。
- 用 `UseApplicationTaskScope` 将队列变化投递到 UI 线程。页面轮询用 `UseTaskScope`，引擎监控仅在前台且页面可见时查询，离开时取消。组合与绘制只读取已有状态。
- 进入常规设置、窗口重新激活或用户刷新时，后台查询各文件类型的有效关联，区分未关联和查询失败。主页只在首次加载偏好时应用，托盘恢复和保存回滚不切页。
- 从窗口任务调用 `RevealInFileManagerAsync` 定位文件，缺失或未知目标只打开已有父目录。Linux 通过 GTK 实际显示后端判断回退资格。Wayland 和受限环境拒绝或取消后停止，仅普通 X11 会话可回退到 `xdg-open`，传入编码后的本地文件 URI。

## 控件与任务

- 操作按钮用 `OnClick`，输入框、开关和下拉框用 `OnChanged`。`Select` 选项根视图提供语义标签。外观仅在设置页通过 `UseThemeAction` 切换，从交互位置圆形扩散并遵守减少动态效果偏好。
- 主窗口只在宽度 920 处切换展开与图标侧栏。搜索框按剩余宽度收缩，保持上下边距、标题字号和任务卡片行高不变。卡片与 `VirtualList.ItemExtent` 共用 `taskCardHeight`。
- 侧栏共用一个 `SidebarSelection` 高亮，按选中行的实际布局位置滑动。保留即时切页、快速连点转向和减少动态效果时直接定位。恢复首页及调整窗口大小时不播放切换动画。
- 列表、设置和可滚动弹窗共用 `UseScrollRail()`，留白放在滚动内容内。检查最小窗口及断点两侧的工具栏、单排任务操作、进度和菜单锚点。
- [任务列表](../../src/ui/task_list.cppm)按状态增量计数。UI 线程提取不可变任务摘要，`RunWorker` 筛选和排序，返回时核对修订号、分类和排序条件。添加顺序用任务 ID，按大小排序时未知大小排最后，重复选择当前项反向。
- 先对完整结果排序再按页取 ID。当前页码框按回车跳转，失焦恢复当前页。翻页时重置虚拟列表滚动位置，列表缩短时校正页码。仅每页条数写入 `behavior.pageSize`，计数和全队列操作不受分页影响。
- 文件分类在 `TaskInfo` 中按文件名和已有的 BT 输出清单判断，不查询磁盘。左侧图标使用 [art.cppm](../../src/ui/art.cppm) 的矢量图形，配色跟随类型和明暗主题，悬停提示与读屏共用本地化名称。
- `VirtualList` 按任务 ID 设键。[任务卡片](../../src/ui/task_card.cppm)只在状态标签、进度和传输指标中订阅实时数据，速度和连接数变化不应触发整表排序或重建操作按钮。
- 状态以服务回传为准，暂停等待引擎确认。详情隐藏链接凭据和查询参数，打开文件及定位目录交给后台线程。
- 校验和操作错误使用当前窗口的 Toast，避免挤动控件或遮挡操作按钮。任务卡片只显示失败状态，原因保留在详情中，恢复历史时不重复提示。
- 新建任务用 `Dialog`，草稿与默认偏好分离。托盘新建和外部请求不得覆盖已有草稿。移除弹窗每次重置删除复选框，勾选时提示永久删除。取消、Esc 和点击遮罩都不提交。

## 浏览器扩展

- 「从商店安装」先注册本机连接，再打开对应商店，不写入离线副本或剪贴板。Chrome 和 Chromium 共用 Chrome 应用商店，Edge 使用 [Microsoft Edge 加载项](https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje)，Firefox 使用 [AMO 条目](https://addons.mozilla.org/firefox/addon/rivulo/)。保留各浏览器的「快速安装」，Firefox 仅临时加载。
- 快速安装由用户触发。后台准备扩展和原生宿主，UI 线程复制路径，后台打开管理页，保留浏览器确认步骤。增删或重命名资源时核对 [desktop.cppm](../../src/app/desktop.cppm) 的复制清单及离线包内容。升级提示依据协议兼容性。
- Windows「断开所有浏览器」与安装互斥，后台注销本机宿主并提示结果，不移除浏览器中的扩展。MSIX 快速安装副本和宿主 JSON 分别存入包的 LocalState 下的不同目录。
- 手动嗅探仅发送用户选中的链接。扩展手动发送和自动接管直接打开独立确认窗，均不显示主窗口待确认按钮。与手动新建共用 `NewTask`，独立维护草稿。接管来源只读，显示域名、文件名和已知大小。手动发送只提供取消和开始下载。接管时将「取消」放在「用浏览器下载」左侧，关窗和 Esc 等同取消。
- 冷启动时确认窗和主界面复用同一原生窗口。用同一关闭回调按当前状态处理，取消链接并唤回主界面后，复测关闭到托盘和退出。
- [请求处理](../rivulo-core/SKILL.md#外部请求与浏览器接管)定义交接结果。[桌面回归](../rivulo-test/SKILL.md#桌面回归)列出窗口和平台检查。
