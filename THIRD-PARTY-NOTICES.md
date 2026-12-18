# 第三方说明

- 下载接口和进程管理参考并改编自 [TinyNext v0.7.17](https://github.com/FarnaHerry/tinynext/tree/25f37632813439ea442fe9b58e441a7162285828) 的 `src/download_engine.cppm` 和 `src/aria2_engine.cpp`。Copyright (c) 2026 FarnaHerry，完整 MIT 许可见 [LICENSE](LICENSE)。
- [aria2-next](https://github.com/AnInsomniacy/aria2-next) 是单独运行的外部程序，按上游 [GPL 许可](https://github.com/AnInsomniacy/aria2-next/blob/v3.1.5/COPYING) 提供。仓库仅保存上游发布的 SHA-256 清单。引擎由用户在本机获取，未纳入 Rivulo 的 MIT 许可。
- [SQLite](https://sqlite.org/copyright.html) 通过 `compat.sqlite3` 引入。
- mcpp 依赖包括 [IXWebSocket](https://github.com/machinezone/IXWebSocket/blob/v12.0.1/LICENSE.txt)（BSD-3-Clause，通过 `compat.websocket` 引入）及 [JSON for Modern C++](https://github.com/nlohmann/json)（MIT）。解析版本见 [mcpp.lock](mcpp.lock)。
