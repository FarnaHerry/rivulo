# <img src="extension/icon128.png" width="44" alt=""> Rivulo

Rivulo 是使用 C++23 和 HuxerUI 构建的开源桌面下载器。支持 HTTP(S) 多任务下载、暂停和继续、取消、重试、历史记录、搜索、筛选与明暗主题。在任务列表右上角点击「＋」，在弹窗中填写地址、文件名和保存位置。移除记录时默认保留本地文件。

新建任务还可填写 SFTP、磁力链接、ED2K 文件链接，或通过「种子」选择本地 Torrent。BT 的实际文件名由种子决定。展开「高级选项」设置同一文件的镜像源、连接数、限速、代理、校验值和 BT 文件编号。HLS 与 DASH 默认自动识别，也可以指定类型、容器和音视频轨道。

队列的 `add` 命令支持可选的 `options` 对象，例如 `{"split":"4","max-download-limit":"2M","media":"auto"}`。选项会保存到本地数据库，请避免填入长期凭据。

## 安装与更新

从 [下载页](https://farnaherry.github.io/rivulo/) 或 [GitHub Releases](https://github.com/FarnaHerry/rivulo/releases/latest) 下载对应平台的文件和 `SHA256SUMS`。安装包与压缩包都包含单独运行的 aria2-next，无需安装开发工具。

| 系统 | 发行格式与使用方式 |
| --- | --- |
| Windows x86_64 | 运行 Setup.exe 打开 HuxerUI 安装向导，默认安装到 Program Files，需要管理员权限。也可完整解压 ZIP 后启动 rivulo.exe |
| macOS Apple Silicon | 解压 ZIP 后将 Rivulo.app 移入「应用程序」 |
| Linux x86_64 | 使用本地包管理器安装 DEB 或 RPM，或解压 tar.gz 后运行 Rivulo/rivulo，也可给 AppImage 添加执行权限后运行 |

从 Windows 0.1.0 或 0.1.1 安装版升级到 0.1.4 时，先退出并卸载旧版，再运行新向导。旧版 NSIS 与新安装器的安装目录和卸载记录独立。保留 `%LOCALAPPDATA%\Rivulo` 状态目录及下载文件，重新为浏览器执行「快速安装」以更新程序路径。

Linux 安装包的窗口标识与 `rivulo.desktop` 对应，压缩包和 AppImage 也包含 GTK 窗口图标。Wayland 桌面可能需要先安装或集成应用启动项才能在任务栏匹配图标。

Linux 以 Ubuntu 24.04 的 glibc 2.39 和 GTK 4.14 为基线。压缩包与 AppImage 也需要系统的 GTK 4、libepoxy、libsoup 3 和桌面字体。缺少 FUSE 时可用 `--appimage-extract-and-run`。Windows 未进行发布者签名，macOS 使用临时签名且未公证，系统可能提示或拦截。

### Linux 软件源

在兼容的 x86_64 Ubuntu、Debian 或 Fedora 上准备 curl 和 GnuPG，检查[安装脚本](https://farnaherry.github.io/rivulo/setup-repo.sh)后运行以下命令。脚本会下载并核对公钥，配置 APT 或 DNF，安装 Rivulo。

```sh
curl -fsSL https://farnaherry.github.io/rivulo/setup-repo.sh | sudo bash
```

公钥指纹为 `463B06853640ECA2D99F7BE4DC5045F159EE4EEA`。将末尾改成 `sudo bash -s -- --repo-only` 可只配置源，改成 `sudo bash -s -- --uninstall` 可移除源配置，保留软件及 RPM 密钥环。以后执行 `sudo apt update && sudo apt upgrade` 或 `sudo dnf upgrade` 即可更新。已有单独安装的 DEB 或 RPM 也可以添加源。APT 使用专用 Signed-By 公钥，DNF 同时检查元数据和软件包签名。

「设置 → 关于」列出 Rivulo、aria2-next、mcpp 和 HuxerUI 的 GitHub 链接。缺少项目图标时显示 GitHub 标志。点击「查看更新」打开最新发行页。退出程序后更新安装包或替换整个应用目录，保留用户状态目录。此版本不在后台下载或安装更新。

## 桌面与外部入口

桌面窗口使用自定义标题栏，可拖动空白区域移动窗口。顶栏显示应用图标和总下载速度。侧栏保留「全部任务」「进行中」「已完成」，已暂停的任务归入「进行中」。点击左下角「设置」，通过「常规」「下载」「网络」「BT」「ED2K」「关于」分页切换。在「常规」的下拉列表中选择启动主页、外观和语言。主页默认为「全部任务」，可选择任一任务分组、引擎监控、浏览器扩展或设置。更改主页在下次启动时生效，从托盘恢复时仍保留原页面。外观可选浅色、深色或跟随系统，语言支持简体中文与英文。手动切换明暗时，新主题从点击处以圆形扩散，减少动态效果时直接切换。

- 点击工具栏的排序图标，选择名称、添加时间或文件大小。当前项左侧的 ↑ 表示升序，↓ 表示降序。再次点击同一项切换方向。默认按添加时间从新到旧排列，未知大小的任务在按大小排序时排在最后。
- 任务卡片下方的第一个图标随状态切换为暂停、继续、重试或打开下载内容。中间三个图标可打开所在位置、复制原始链接（本地种子复制路径）、查看实时详情。末尾图标用于取消下载或移除记录。
- 移除时默认只删记录。勾选「同时删除本地下载文件」并确认后会永久删除任务清单内的文件，不经过回收站。目录和清单外的文件会保留。若没有可确认的下载文件，该选项不可用。旧版已完成的单文件记录仅能核对路径和大小。命令行队列的 `forget` 也默认保留文件，仅在明确传入 `"deleteFiles":true` 时删除。
- 已完成的 BT 任务按引擎返回的实际文件名或顶层目录打开。旧记录无法确认实际文件时，只能打开所在目录。详情隐藏网址中的登录信息和查询参数，复制链接仍包含这些内容。
- 工具栏上的暂停、继续和重试作用于整个队列，包括搜索和分类之外的任务。重试只处理失败项，保留手动取消的任务。较窄窗口用图标显示侧栏，悬停可查看分类和数量。
- 「下载」可更改默认保存目录和每个新任务的最大连接数（1–64，默认 64）。实际连接数取决于文件大小、服务器和下载协议。单次任务仍可通过「高级选项」覆盖。点击「取消」、按 Esc 或点弹窗外部即可关闭。查看外部链接时，点关闭或弹窗外部会保留链接，只有「忽略链接」会丢弃它。
- 「队列与带宽」可调整并发任务数（默认 5）和总下载限速（默认不限），直接更新当前的 aria2-next 实例。「新任务的网络设置」控制最大尝试次数、重试间隔、接收超时和最小分片，按创建任务时的选项保存。
- 「BT」为新建种子和磁力任务设置连接上限、上传槽位、首尾分块优先、做种时间上限和节点发现方式（DHT、PEX、LPD）。默认按引擎分享率 1.0 停止做种，可选「不做种」或设置最长时间。
- 「ED2K」的连接上限、上传槽位和 UPnP 端口映射作用于整个引擎，运行中可调整。UPnP 默认沿用引擎的开启状态。优先下载首尾分块只影响新建 ED2K 文件任务。BT 与 ED2K 可分别恢复默认值。
- 最小化按钮和 Windows 任务栏最小化操作将窗口保留在任务栏。「设置 → 常规 → 窗口与通知」的「关闭窗口时收至系统托盘」默认开启。点击主窗口「×」隐藏窗口，点击托盘图标恢复。禁用该选项或系统不支持托盘时，关闭主窗口退出程序。托盘右键菜单可新建下载、批量控制任务或退出应用。升级时沿用旧版托盘开关的选择。关闭系统通知后仍有应用内提示。
- 启用「轻量级托盘模式」后，关闭主窗口到托盘时会释放原生窗口和界面资源。下载、通知和托盘继续运行，唤回时重新创建窗口。该选项默认关闭，依赖「关闭窗口时收至系统托盘」。
- Release 版每个状态目录只运行一个桌面实例，再次启动会唤回窗口。Debug 版允许多开，后续实例使用 `debug-2/`、`debug-3/` 等独立子目录。命令行与浏览器宿主不受桌面单例限制。
- 桌面偏好保存在状态目录的 `settings.json`。Windows 默认使用 `%LOCALAPPDATA%\Rivulo`，Linux 和 macOS 使用 `$XDG_STATE_HOME/rivulo` 或 `~/.local/state/rivulo`。要手动修改文件，请先退出程序。可用 `download.connectionsPerDownload` 指定新任务的连接上限。
- 升级后首次启动桌面应用时，若没有 JSON 文件，会读取旧数据库的偏好，保留已保存的连接数。任务、进度和单个任务的选项仍保存在 `rivulo.db`。设置变更合并写入临时文件后替换原文件，退出前完成保存。损坏的配置备份为 `settings.json.broken-*` 后恢复默认值，遇到不支持的版本会保留原文件。

### aria2-next 引擎监控

侧栏「引擎监控」显示当前实例的运行状态、版本、进程 ID、本地 RPC 地址、运行时长、上下行速率和任务队列。页面可见时每秒刷新，查看状态不会启动引擎。页面不展示 RPC 密钥。

- 可手动启动、停止或重启引擎。新建或继续下载时也会按需启动。
- 有下载中或排队的任务时，先选择「全部暂停」。待引擎确认后再停止或重启。暂停的任务保留进度，点击「全部继续」可恢复。
- 队列命令 `engine_status`、`engine_start`、`engine_stop`、`engine_restart` 仅作用于该队列自己的引擎。返回 `blocked: true` 表示有任务尚未暂停，本次停止或重启未执行。

### 默认打开方式

在「设置 → 常规 → 默认打开方式」里管理本地 `.torrent` 文件、`magnet:` 磁力链接和 `ed2k:` 文件链接。每行显示 Rivulo 是否为该类型的默认应用。进入页面和窗口重新激活时自动检测，也可点击刷新按钮。系统查询失败时显示「无法检测」。

- Windows 点击「管理默认应用」为当前用户注册 Rivulo，然后在系统设置里选择要关联的文件或协议。便携版移动位置后请重新注册。
- Linux 按类型点击「设为默认」，需要桌面环境提供 `xdg-mime`。macOS 请使用打包的 Rivulo.app，按系统提示确认。
- 打开文件或链接时会唤起主窗口，点击「下载」才入队。已有草稿时可稍后在侧栏点击「确认下载」。系统关联由操作系统管理，不写入 settings.json。

### 外部链接与浏览器扩展

- `rivulo add URL` 将单条 HTTP(S) 链接存入收件箱。下次启动或切回 Rivulo，点击「确认下载」，检查地址与保存位置后开始下载，或忽略该链接。待确认链接保存在本机状态目录中。
- MCP 客户端配置可执行文件的绝对路径，参数为 `["mcp"]`。通过 stdio 暴露 `propose_download`，参数为 `{"url":"https://example.org/file"}`。成功代表等待确认。
- 打开侧栏「设置」上方的「浏览器扩展」，确认浏览器，点击「快速安装」。Windows 会尝试预选默认浏览器。Rivulo 会为当前用户准备扩展、注册本地宿主、复制加载路径并尝试打开浏览器的扩展管理页。该页也能再次复制路径或打开目录。
- Chrome、Edge 或 Chromium 的扩展尚未上架。在扩展管理页开启开发者模式，选择「加载已解压的扩展程序」并粘贴目录路径。右键网页链接选择「发送链接到 Rivulo」，回到应用确认后才开始下载。
- 扩展支持 Firefox 140 或更高版本，在[临时加载页面](https://extensionworkshop.com/documentation/develop/temporary-installation-in-firefox/)所述的 `about:debugging → 此 Firefox` 中选择「临时载入附加组件」，粘贴已复制的 `extension-firefox/manifest.json` 完整路径。当前扩展未签名，重启 Firefox 后需要重新加载。Firefox 与 Chromium 的扩展目录和本地宿主授权分开保存。
- Chromium 系浏览器也可手动加载源码中的 `extension/` 文件夹，复制扩展 ID，再运行 `python scripts/register_host.py <Rivulo可执行文件路径> <扩展ID> --browser chrome` 注册当前用户的本地宿主，另支持 `edge` 和 `chromium`。安装应用不会自动注册。

#### 扫描页面资源（0.1.3 起）

点扩展图标，选择「嗅探当前页」。即使关闭自动接管，也可在普通 HTTP(S) 网页中手动查找音视频、文件和图片。选择「下载」后在 Rivulo 确认。扫描不主动请求文件，不保存结果，不读取 Cookie 或请求头。每类最多显示 60 项。仅在当前顶层页面中识别链接和已加载的资源地址，包含可见的 HLS、DASH 清单地址。找不到音视频时可以先播放再扫描。不解析 blob、受保护的媒体或跨域子框架，需登录的资源可能无法直接下载。

扩展通过浏览器的 Native Messaging 与本机通信，未开放网络端口。浏览器按宿主注册清单授权，桌面端也检查来源 ID。手动注册只添加已核验的 ID，无需填写共享 Token。

#### 浏览器下载接管（0.1.2 起）

1. 桌面端与扩展独立更新。[下载页](https://farnaherry.github.io/rivulo/#extensions) 分别列出各浏览器的扩展版本。连接正常时，升级桌面端无需重装或重新加载扩展。扩展面板按通信协议判断兼容性，当前协议为 `1`。若移动了桌面程序导致连接失败，请重新执行「快速安装」以更新路径。需要更新离线扩展时，执行「快速安装」后在浏览器中重新加载扩展并刷新已打开的网页。
2. 在工具栏的 Rivulo 面板主动开启「接管浏览器下载」。扩展在 HTTP(S) 网页中识别普通左键点击的下载链接（带 `download` 属性或常见压缩包、安装包后缀），在发出请求前拦截。脚本触发、重定向等无法提前识别的下载尝试在浏览器创建任务后暂停。扩展必要时尝试启动桌面端，使用单独的确认窗显示来源域名、建议文件名、已知大小和保存目录。已打开的主窗口及草稿保持原状态。手动发送独立排队，扩展也可以单独关闭自动接管。Linux 宿主路径默认在 `~/.config/google-chrome/NativeMessagingHosts/`，自定义配置、沙盒或系统前台策略可能影响连接或唤起。
3. 点击「取消」、关窗、Esc 或两分钟未确认即取消，只有点击「用浏览器下载」才会发起浏览器下载或继续原请求。接管前无法连接桌面端时由浏览器处理。确认开始时会复核请求，交接后失败不会自动另开浏览器下载。提前拦截成功时不会创建浏览器下载记录。兜底拦截可能短暂显示浏览器任务，取消或由 Rivulo 接管后，扩展只清理本次由它取消的记录，不清空历史或删除本地文件。引擎接收后的网络失败可在 Rivulo 重试。1.5 秒内连续点击同一来源、链接、名称和大小的任务，会在首次决定仍未完成时共用确认结果。
4. 确认框优先采用浏览器建议的文件名。已有文件、断点文件或正在使用的路径会自动避让，例如 `报告 (1).pdf`。手动新建任务仍需自行处理重名。
5. 扩展向本机发送完整下载链接、建议文件名和已知大小，不传本地目录、Cookie、请求头或 POST 请求体。私密窗口、其他扩展发起的下载、浏览器已标记为不安全的下载以及 blob、data 等链接不接管。提前拦截时尚无响应头或浏览器安全判定，交回浏览器会新发请求。需要登录、来源校验或表单提交的文件建议提前排除网站。小文件可能在暂停前已经完成。
6. 「下次下载使用浏览器」跳过一次符合条件的请求。「网站排除规则」支持域名或网址，匹配下载地址、已知来源与子域名，不影响手动发送。Firefox 可另行为指定 HTTPS 主机授权，对直接访问的 GET 附件尝试提前拦截。退回时浏览器继续原响应。这项可选功能需要网页请求权限，首次使用该功能时需在面板中添加要检查附件的网站。Firefox 普通下载先检查本地宿主和已接收字节，极小文件可能直接完成。若下载源不支持续传，暂停后可能需要在浏览器中重试。
7. [扩展隐私说明](website/privacy.html) · [商店注册、打包和审核材料](docs/extension-stores.md)。运行 `python scripts/package.py --extensions` 单独生成离线扩展，或用 `python scripts/package.py --store` 生成商店草稿包。从 0.1.3 起允许 Chrome 商店条目和离线版分别连接，商店安装入口尚未开放。测试商店版时，先用新版桌面端执行一次「快速安装」更新本机授权，避免同时启用两个扩展。如需从 v0.1.2 升级并使用页面嗅探，请更新到支持该功能的扩展。

## 构建与运行

安装 [mcpp](https://github.com/mcpp-community/mcpp)、Git、Python 3.10+ 和已登录的 [GitHub CLI](https://cli.github.com/) 后，从仓库根目录构建。无参数启动 HuxerUI 窗口。

```sh
python scripts/setup_hui.py
python scripts/fetch_engine.py
mcpp build
mcpp run
```

准备脚本在 `.deps/HuxerUI` 获取固定提交，复用可用的相邻仓库对象。仅在此私有副本关闭 mcpp 的通用 WiX 插件。Windows 图形安装向导由 HuxerUI 的 CMake 打包功能单独构建。

脚本按 [校验清单](engines/checksums.sha256) 获取本机版本并校验 SHA-256。初次安装后可离线启动引擎。以下命令可单独验证控制台下载。

```sh
mcpp run -- engine
mcpp run -- download https://github.com/AnInsomniacy/aria2-next/releases/download/v3.1.5/aria2-next-3.1.5-checksums.sha256 target/example.sha256
```

程序从可执行文件旁的 `engines/` 启动引擎，开发构建也会检查源码根目录下的 `engines/`。下载命令的最后一个参数是新文件路径，已有文件不会覆盖。Windows 默认把引擎状态放在 `%LOCALAPPDATA%\Rivulo\aria2-state`。可用 `RIVULO_STATE_DIR` 指定独立的状态根目录。

## 后台队列

从仓库根运行 `mcpp run -- queue`。每行输入一个 JSON 命令，标准输出逐行返回有变化的任务。添加任务用 `{"op":"add","url":"https://example.org/","path":"target/page.html"}`。按返回的 ID 执行 `{"op":"pause","id":1}`，也可用 `resume`、`cancel`、`retry`。`pause_all`、`resume_all`、`retry_failed` 不需要 ID，分别暂停运行和排队中的任务、继续已暂停任务、重试失败任务。用 `forget` 移除已停止的记录，保留文件。输入 `{"op":"quit"}` 退出。

队列将任务 ID、原始地址、目标路径和状态写入状态目录中的 `rivulo.db`，该文件可能含有私人下载链接。引擎在同目录的 `aria2-state/` 管理分片。重启队列时恢复未完成任务，保留已暂停任务和历史记录。单文件 `download` 不写队列数据库。

## 验证与更新

运行 `python tests/engine_smoke.py` 启动本地 HTTP 服务和真实引擎，检查下载、暂停恢复、取消、移除记录、404 和防覆盖。存在多个构建时，在命令末尾指定可执行文件路径。测试使用临时目录，持续集成覆盖 Windows x86_64、Linux x86_64 和 macOS arm64。

维护者可用 `python scripts/fetch_engine.py --update` 获取最新正式版并更新校验清单。更新后检查清单差异、运行引擎版本命令和集成测试。普通构建不会自动升级引擎。

## 打包

Windows 请准备带 C++ 桌面开发组件的 Visual Studio 2022 或更新版本、CMake 3.24+ 和 .NET 6 或更新的运行时。打包脚本从固定版本的 HuxerUI 生成多语言安装界面，由框架校验并恢复 WiX v5 依赖。安装器与便携 ZIP 使用同一份程序、引擎、扩展与许可文件。Linux 打包时同时生成两种浏览器扩展 ZIP。x86 平台的 64 位下载文件统一标为 `x86_64`，Apple Silicon 仍标为 `arm64`。

[发布工作流](.github/workflows/pages.yml) 在正式版发布后或手动触发时读取最新稳定版，核对 Release 文件、构建下载页并签名。发布前将全部安装包、扩展、引擎源码和 SHA256SUMS 上传至草稿。签名密钥使用仓库 Secret `RIVULO_REPO_SIGNING_KEY`，对应[公钥](packaging/rivulo.asc)。若由不会触发 release 事件的自动化发布，需在 main 上手动运行该工作流。

持续集成在干净的三平台运行器上执行 Release 构建、集成测试和 `python scripts/package.py`。打包脚本需要 Python 3.11+，每次使用只含一个目标构建的干净目录。Linux 发行版用 `mcpp build --release --sysroot path:/` 链接系统 GTK。完整依赖和无显示器的启动方式见 [工作流](.github/workflows/desktop.yml)。产物位于 `target/dist/`。

## 项目结构

| 路径 | 用途 |
| --- | --- |
| `src/main.cpp` | 控制台入口与单任务验证流程 |
| `src/app/` | 后台任务管理和变化通知 |
| `src/storage/` | SQLite 任务记录与稳定 ID |
| `src/ui/` | HuxerUI（HUI）桌面界面 |
| `src/core/` | 下载接口、aria2-next 子进程与 WebSocket JSON-RPC |
| `engines/` | 上游校验清单，二进制文件仅保存在本地 |
| `assets/` | 图标等静态资源 |
| `tests/` | 本地集成测试 |
| `project-skills/` | 按任务组织的开发与验证指南，见 [AGENTS.md](AGENTS.md) |

## 许可证

[MIT](LICENSE) © 2026 FarnaHerry。外部引擎和依赖的来源见 [第三方说明](THIRD-PARTY-NOTICES.md)。
