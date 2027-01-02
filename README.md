# <img src="assets/rivulo-128.png" width="44" alt=""> Rivulo

Rivulo 是一款开源桌面下载器，内置 aria2-next，支持断点续传、批量管理和浏览器下载接管。可下载 HTTP(S)、SFTP、BT、磁力链接和 ED2K 资源，也支持 HLS 和 DASH 流媒体。

**[下载 Rivulo](https://farnaherry.github.io/rivulo/)** · [English](https://farnaherry.github.io/rivulo/en.html) · [联系与支持](https://farnaherry.github.io/rivulo/support.html#zh) · [发行说明与校验值](https://github.com/FarnaHerry/rivulo/releases/latest) · [浏览器扩展](docs/browser-extension.md) · [扩展仓库](https://github.com/FarnaHerry/rivulo-extension)

## 安装与更新

| 平台 | 安装方式 |
| --- | --- |
| Windows x86_64 | 下载 `.exe` 安装版，或解压 `.zip` 便携版后启动 `rivulo.exe` |
| macOS arm64（Apple Silicon） | 解压 ZIP，将 `Rivulo.app` 拖入「应用程序」 |
| Linux x86_64 | 直接安装 DEB 或 RPM 时会检测并补充 [APT 或 DNF 软件源](docs/user-guide.md#linux-软件源)，后续可随系统更新。也可下载 AppImage 或 tar.gz |

从 0.1.20 起，桌面下载文件按[发行命名规范](docs/development.md#发行文件命名)使用 `Rivulo-版本-系统-架构` 作为文件名主体。Windows 安装版和便携版仅用扩展名区分。历史版本保留原名。

从 0.1.21 起，Windows 安装向导会显示安装步骤和目标目录。重新运行同版本安装包可选择修复或卸载，安装失败时可查看日志或复制诊断信息。

从 0.1.18 起，Windows 安装包使用 `Rivulo` 作为产品名和发布者。安装版的通知快捷方式显示为 `Rivulo`，便携版显示为 `Rivulo Portable`。浏览器本机通信仍使用 `io.github.farnaherry.rivulo`。

从 0.1.6 起，可在「设置 → 关于」检查更新。Windows 安装版、macOS 应用和 Linux AppImage 支持下载并验证更新，确认后安装并重启。0.1.5 及更早版本需先[手动升级](docs/user-guide.md#安装与更新)。

Windows 版本尚无 Authenticode 签名，macOS 版本未公证。详见 [Code signing policy](https://github.com/FarnaHerry/rivulo/blob/main/docs/code-signing.md)。

## 开始下载

1. 点击右上角「＋」，粘贴链接或选择本地种子文件。
2. 确认文件名和保存位置，点击「开始下载」。任务卡片左侧用图标区分文件类型，悬停可查看类别。状态标签显示实时速度和连接数。切换左侧导航时，选中背景会滑到新位置。缩窄窗口后，侧栏收起为图标，任务卡片保持等高。可按文件名搜索，按名称、大小或添加时间排序。在列表底部选择每页条数，或修改当前页码后按回车跳转。
3. 想从浏览器发起下载，打开侧栏「浏览器扩展」，Chrome、[Edge](https://microsoftedge.microsoft.com/addons/detail/jodppeimahjgpgcchmcaapiocmjkhhje)、Chromium 和 [Firefox 140 及以上](https://addons.mozilla.org/firefox/addon/rivulo/) 可选「从商店安装」，也可用「快速安装」加载离线扩展。手动发送链接和自动接管都会直接弹出独立确认窗，点击「开始下载」后才创建任务。自动接管默认关闭，仅接管[符合条件的 HTTP(S) 链接](docs/browser-extension.md#自动接管)。

Windows 用户卸载前可在「浏览器扩展」点击「断开所有浏览器」，[移除本机连接及空的宿主键](docs/browser-extension.md#断开-windows-本机连接)。单独构建的 [Store MSIX](docs/development.md#打包与发布) 需要 Windows 11，由商店管理更新。正常卸载会删除包内宿主 JSON，可能留下失效注册项。重新安装并启动桌面端，或用新版便携版 [`disconnect-msix`](docs/cli.md#清理-windows-msix-浏览器连接) 可清理这些注册项。

主窗口和浏览器下载确认窗在 Windows、macOS 和 Linux 上统一使用圆角外框，最大化或全屏时切换为直角。从 0.1.20 起，Windows 在支持的系统上等首帧绘制完成再显示窗口，减少启动时系统标题栏闪现。

移除记录默认保留本地文件。系统托盘可用时，关闭主窗口默认将 Rivulo 收至托盘，下载继续进行。后台下载完成或失败时，Rivulo 默认发送系统通知，可在「设置 → 常规」关闭。Linux 桌面支持通知操作时，点击通知可唤回主窗口。要退出程序，请在托盘菜单选择「退出」。

## 更多文档

[任务管理与设置](docs/user-guide.md#管理下载) · [命令行与 MCP](docs/cli.md) · [从源码构建（HuxerUI 775ab77）](https://github.com/FarnaHerry/rivulo/blob/main/docs/development.md)

## 许可证

[MIT](LICENSE) © 2026 FarnaHerry。aria2-next 及其他依赖的许可与来源见[第三方说明](THIRD-PARTY-NOTICES.md)。
