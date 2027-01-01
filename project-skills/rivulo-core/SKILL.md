---
name: rivulo-core
description: 修改下载队列、aria2-next、任务与配置存储、单例、外部请求或迁移 TinyNext 代码时使用。
---

# 下载核心与应用服务

## 队列与引擎

- [DownloadEngine](../../src/core/download_engine.cppm) 定义接口。[DownloadService](../../src/app/download_service.cppm) 在一个工作线程上串行处理命令。按任务 ID 关联异步结果，忽略已移除任务的迟到事件。
- `src/core/aria2/` 内由 `process` 管理子进程，`rpc` 通过本机 WebSocket 收发消息，`engine` 映射任务。通知只负责唤醒，状态、进度和错误以 `tellStatus` 为准。退出只停止本实例启动的进程。
- 每个引擎实例首次提交种子或磁力链接前，用 `getBtSessionStatus` 等待 libtorrent 初始化，最多 30 秒。启动成功后再提交任务，不重发添加请求。普通 RPC 仍限 5 秒，非 BT 任务不启动 BT 会话。
- 下载中的实时连接数取自 `tellStatus.connections`，离开下载状态时清零，不写入任务库。`split` 仅表示配置上限。
- 状态查询不得启动引擎或暴露 RPC 令牌。停止或重启前在工作线程复核状态，下载中或排队时拒绝操作。已暂停任务保存 GID，继续时再提交。
- 托盘、界面和命令行共用 `acceptsBatch` 与 `batch`。执行时重新筛选，批量重试仅处理失败任务。
- 只转发适配器允许的选项。本地种子用 `addTorrent`，种子和磁力链接不强制 `out`。总并发、总限速、ED2K 连接数、上传槽位及端口映射通过 `changeGlobalOption` 更新。每任务连接数等默认值仅在新建时填入，保留显式值及历史任务参数。

## 存储与文件

- [DesktopInstance](../../src/app/instance.cppm) 先锁定状态目录。普通重复启动时 Release 唤回主窗口，Debug 使用独立的 `debug-N` 目录。浏览器和系统关联请求仍交给主实例。
- [TaskRepository](../../src/storage/task_repository.cppm) 独占队列数据库。先加载全部历史，再用原 GID 和路径恢复未完成任务，暂停项等待用户继续。数据库异常时保留原库。
- [SettingsRepository](../../src/storage/settings_repository.cppm) 仅在桌面配置缺失时读取旧 `preferences` 表。损坏时先备份，未知版本禁止覆盖。合并写入后用临时文件替换，失败时回滚偏好并尝试恢复引擎限制，退出前写完。命令行队列不加载桌面偏好。
- BT 完成后用 `getFiles` 确认顶层目标并保存文件清单。无法确认时只允许定位保存目录。`forget` 只移除记录，明确要求删除文件才走 `forgetFiles`。
- 删除前先验证整份清单，检查路径归属、符号链接、普通文件类型、大小、可用的修改时间及其他活动任务占用情况。无法验证就拒绝删除，禁止递归清理目录。

## 外部请求与浏览器接管

- [命令行入口](../../src/main.cpp) 中 `queue` 通过 JSON Lines 直接操作队列。`rivulo add` 和 MCP 的 `propose_download` 走[收件箱](../../src/app/inbox.cppm)的 `.url` 待确认记录。系统关联走 `.open`，仅接受本地种子、磁力链接和 ED2K 文件链接。
- 原生消息入口核对扩展来源。Chromium 用 `allowed_origins`，Firefox 用 `allowed_extensions`。`ping` 只报告协议和运行状态，只有带 `launch` 的有效下载请求可启动桌面端。`.url` 与临时接管 `.capture` 仅接受 HTTP(S)。扩展手动发送使用 `.manual.url`，与接管共用独立弹窗队列。手动请求立即回复 `queued`，无宿主心跳、超时或退回握手，确认写入任务或取消后移除。
- Windows 11 MSIX 只允许[清单](../../packaging/msix/AppxManifest.xml)中的四个 HKCU 宿主键排除虚拟化，宿主 JSON 写入包的 LocalState。桌面启动时清理失效的本包映射，保留空叶键至正常退出以支持同进程重连。显式断开时核对默认值和已有 JSON 的宿主、类型和程序路径，保留其他值和子键。直接卸载后可用新版便携版 `disconnect-msix`，兼容旧测试包的外部 JSON。
- 扩展各入口共用 [download-url.js](../../vendor/rivulo-extension/extension/download-url.js)，与收件箱的 16 KiB 上限保持一致。在阻止点击、消耗跳过标记或暂停下载前检查可见的原始及最终地址，不额外探测网络。
- 接管只接收链接、建议文件名和已知大小，目录由桌面端决定。避让已有文件、`.aria2` 和在用路径。确认时匹配请求文件与原链接，过期请求不得入队。
- `review` 返回 `pending` 后，支持复核的请求经 `.checking` 确认扩展仍持有原请求或暂停的任务，再进入 `.taking`。保留旧版仅传链接的兼容路径。任务持久化且引擎接收成功后才返回 `accepted`。
- 接管前连接失败放行。`review` 进入待确认后，取消、关窗、超时或交接失败按 `cancelled` 处理。桌面端仅在用户选择「用浏览器下载」时返回 `returned`。兜底拦截仅清理本次取消的浏览器记录。

## 迁移参考

仅迁移时查阅相邻 `../tinynext/src/` 的 `download_engine.cppm` 和 `aria2_engine.*`。记录来源提交、许可与依赖，不引入旧界面、配置目录或个人会话。验证见[核心与存储回归](../rivulo-test/SKILL.md#核心与存储回归)。
