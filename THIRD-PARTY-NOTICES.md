# 第三方说明

- 下载接口和进程管理参考并改编自 [TinyNext v0.7.17](https://github.com/FarnaHerry/tinynext/tree/25f37632813439ea442fe9b58e441a7162285828) 的 `src/download_engine.cppm` 和 `src/aria2_engine.cpp`。Copyright (c) 2026 FarnaHerry，完整 MIT 许可见 [LICENSE](LICENSE)。
- Chrome、Edge、Chromium、Firefox 的 64 px 标识取自 [browser-logos](https://github.com/alrra/browser-logos/tree/58881b84c4d73adc03c06fa2c275a7abee02d935/src)，仅用于标明扩展适用的浏览器。标识和商标均归各自权利人所有。
- [aria2-next](https://github.com/AnInsomniacy/aria2-next) 是单独运行的外部程序，按上游 [GPL 许可](https://github.com/AnInsomniacy/aria2-next/blob/v3.1.5/COPYING) 提供。仓库仅保存上游发布的 SHA-256 清单。源码构建时单独获取，发行包内含上游原版二进制和 GPL 文本。引擎不属于 Rivulo 的 MIT 许可。对应的 [v3.1.5 源码与构建脚本](https://github.com/AnInsomniacy/aria2-next/tree/86d0a1b18eb0637bf299ac45b37952b34ddff038) 也随发行版单独提供。
- [HuxerUI](https://github.com/FarnaHerry/HuxerUI/tree/f867c9ee0a9ad258d9c58a02c3fadd557a5ac1a2) 使用固定提交，发行包包含该提交根目录的 LICENSE（含 Unicode 声明）。Windows 安装向导采用该版本的 Windows 项目模板和安装器组件，通过 [WiX Toolset 5.0.2](https://github.com/wixtoolset/wix/tree/v5.0.2) 构建。
- 关于页使用缩放为 96 px 的 [aria2-next 图标](https://github.com/AnInsomniacy/aria2-next/blob/v3.1.5/docs/media/aria2-next-icon.png) 和 [HuxerUI 标志](https://github.com/HuxerUI/HuxerUI/blob/3730c01c5bf14ecbf6dce5a123a45cb932707337/docs/assets/HuxerUI-logo.svg) 的小尺寸版本（提取 SVG 中的 `hui-small` 图形和渐变）。缺少项目图标时使用 [GitHub Octicons 的 mark-github](https://github.com/primer/octicons/blob/main/icons/mark-github-24.svg)，见 [MIT 许可](packaging/licenses/Octicons.txt)。标志仅用于指明项目或链接目的地，商标归各自权利人所有。
- [SQLite](https://sqlite.org/copyright.html) 通过 `compat.sqlite3` 引入。
- mcpp 依赖包括 [IXWebSocket](https://github.com/machinezone/IXWebSocket/blob/v12.0.1/LICENSE.txt)（BSD-3-Clause，通过 `compat.websocket` 引入）及 [JSON for Modern C++](https://github.com/nlohmann/json)（MIT）。解析版本见 [mcpp.lock](mcpp.lock)。
