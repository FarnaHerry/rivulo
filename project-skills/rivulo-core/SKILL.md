---
name: rivulo-core
description: 迁移 TinyNext 下载核心、设计任务接口或修改 aria2-next 进程和文件行为时使用。
---

# 下载核心

## 引擎与应用层

- `src/core/download_engine.cppm` 定义接口。`src/app/download_service.cppm` 在单个工作线程上串行执行引擎命令，按应用任务 ID 通知变化。界面通过该服务提交操作。
- `src/core/aria2/` 的 `process` 管理子进程，`rpc` 通过一条本机 WebSocket 收发 JSON-RPC 和通知，`engine` 映射命令和状态。通知只唤醒调用方，最终状态、进度和错误由 `tellStatus` 确认。
- `src/main.cpp` 中的 `probe` 验证单个任务，`queue` 用 JSON Lines 驱动后台服务。使用 `tests/engine_smoke.py` 验证两条路径。
- `src/storage/task_repository.cppm` 独占打开队列数据库，按任务持久化状态变化。启动时先读取全部历史，暂停项留在本地直到用户继续。恢复时复用原 GID 和目标路径，分片校验由引擎管理。数据库打开或读取失败时保留原库。
- 托盘与命令行共用 `DownloadService::batch`，在工作线程按实时状态筛选，批量重试应跳过已取消任务。
- `DesktopInstance` 在打开桌面数据库前加锁。Release 重复启动发送激活请求，Debug 多开时分别使用独立状态目录。
- 引擎监控只读当前实例状态，不得触发启动或暴露令牌。停止和重启在工作线程复核任务，活动或排队时拒绝操作，暂停项保留 GID 和进度，继续时重新提交。
- 全局并发、总限速和 ED2K 的连接上限、上传槽位、UPnP 映射在后台用 `changeGlobalOption` 更新。重试、超时、分片、BT 参数和 ED2K 首尾分块优先只在新建下载时写入任务选项，不覆盖恢复记录。
- 桌面偏好由 SettingsRepository 读写状态目录的 settings.json，缺文件时只读迁移旧 preferences 表。后台合并保存，退出前写完。命令行队列不读写桌面偏好。新任务默认 64 连接，保留历史任务选项。
- 系统文件关联仅接受本地种子、磁力链接和 ED2K 文件链接。独立使用 .open 待确认记录，复用主实例，不能覆盖已有草稿或自动下载。保持 .url 和 .capture 的 HTTP(S) 限制。
- 浏览器接管仅传 HTTP(S) 链接、建议文件名和已知大小，不能指定目录。检查已有文件、.aria2 与在用路径并避让重名。新扩展在 .checking 阶段复核暂停状态后才能进入 .taking，兼容旧版仅传链接。仅当桌面确认同一请求、持久化任务且引擎接收成功时，原生宿主才返回 accepted。区分 review 的 pending、accepted、cancelled 和显式 returned。接管前连接失败放行，关窗、超时和接管后失败取消。普通右键发送和临时接管独立排队。仅带 launch 的有效链接可启动桌面主实例，连接检测不得唤醒。原生消息入口核对扩展来源，扫描仅按需在页面执行，不保存结果或传未选中的地址。

## 迁移参考

相邻的 `../tinynext/` 仅供迁移时查阅。先确认来源版本，再按需查看以下文件。

| TinyNext 源文件 | 关注点 |
| --- | --- |
| `src/download_engine.cppm` | `DownloadEngine` 接口、任务状态和 `TaskView` |
| `src/aria2_engine.cppm`、`src/aria2_engine.cpp` | `Aria2Engine` 的进程管理、RPC 和事件通知 |

迁入代码时记录来源提交、许可和依赖。先明确 Rivulo 需要的接口，再引入对应实现，避免把旧界面、配置目录或用户会话带入本项目。

## 实现与验证

- 核心模块放在 `src/core/`。将 aria2-next 的进程、连接和协议细节留在实现内部，保持接口可脱离窗口测试。
- 仅传递引擎适配器白名单中的任务选项。种子通过 addTorrent 上传元数据，磁力和种子都不强制 out。使用本地私有种子与 HTTP Web Seed 验证，避免依赖公共种群。
- BT 完成后按 getFiles 确认保存目录内的顶层目标并持久化。无法确认时保留任务完成状态，只允许定位到保存目录。
- forget 默认只删除记录。明确勾选后才使用 forgetFiles，删除前核对任务文件清单、路径、大小及可用的修改时间，禁止递归删除目录。覆盖同目录无关文件、目标已替换和失败保留记录的回归。
- 按任务 ID 核对异步结果，避免迟到的事件恢复已移除的任务。退出时仅停止本实例拥有的进程和后台工作。
- 使用临时目录和可控的测试源验证开始、暂停、恢复、取消和失败。单独检查移除任务后文件是否保留，不使用个人下载目录做回归。
