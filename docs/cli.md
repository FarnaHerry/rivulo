# 命令行与 MCP

[返回首页](../README.md) · [配置与任务记录](user-guide.md#配置与任务记录)

以下示例用 `rivulo` 表示程序路径。Windows 可用 `.\rivulo.exe`。从源码运行时，把 `rivulo` 替换为 `mcpp run --`。

## 发送到桌面端

```sh
rivulo add https://example.org/file.zip
```

`add` 将单条 HTTP(S) 链接保存在本机收件箱。启动或切回 Rivulo，点击「确认下载」，检查地址和保存位置。关闭普通确认弹窗会保留链接，选择「忽略链接」才会丢弃。

MCP 客户端使用以下配置。把 `command` 替换为本机可执行文件的绝对路径。

```json
{
  "mcpServers": {
    "rivulo": {
      "command": "/absolute/path/to/rivulo",
      "args": ["mcp"]
    }
  }
}
```

通过标准输入输出调用 `propose_download`，参数为 `{"url":"https://example.org/file.zip"}`。调用成功表示链接已提交，仍需用户在桌面端确认。

## 清理 Windows MSIX 浏览器连接

如果卸载 MSIX 前没有断开浏览器，可在同一 Windows 用户下从支持此命令的便携版目录运行以下 PowerShell 命令。

```powershell
$process = Start-Process -FilePath .\rivulo.exe -ArgumentList disconnect-msix -Wait -PassThru
$process.ExitCode
```

便携版检查当前用户的四个 Rivulo 宿主键，清理指向默认包族 `farna.Rivulo_kghzxjve4eqxj` 的 LocalState 下已丢失 JSON 的注册项，不删除已安装包内的文件。它也兼容早期测试包的两个外部宿主目录，核对已有 JSON 的宿主名、类型和执行别名后再移除。已安装的 MSIX 版本运行该命令相当于「断开所有浏览器」，只处理当前包。返回 0 表示处理完成或没有匹配项。返回 1 表示未能完成清理，例如 JSON 损坏、指向其他安装或权限不足。不会卸载应用或扩展。

## 直接下载

```sh
rivulo engine
rivulo download https://example.org/ page.html
```

`engine` 显示引擎版本。`download` 立即下载单个文件，最后一个参数是目标路径。请使用新文件名，已有文件不会被覆盖。此命令不写入任务队列。

## 后台队列

运行 `rivulo queue`，每行输入一条 JSON 命令，任务状态变化也会逐行输出。与 `rivulo add` 不同，队列的 `add` 会直接开始下载。

```json
{"op":"add","url":"https://example.org/","path":"page.html","options":{"split":"4","max-download-limit":"2M","media":"auto"}}
```

`options` 可省略，选项值使用字符串。任务事件中的 `connections` 是当前连接数，非下载状态下为 0。`options.split` 指定连接上限。以下命令中的 `1` 请替换为实际返回的任务 ID。

| 操作 | 示例或可用指令 |
| --- | --- |
| 暂停、继续、取消、重试 | `{"op":"pause","id":1}`，将 `pause` 换成 `resume`、`cancel` 或 `retry` |
| 整个队列 | `{"op":"pause_all"}`、`{"op":"resume_all"}`、`{"op":"retry_failed"}` |
| 移除已停止任务的记录 | `{"op":"forget","id":1}`，默认保留文件 |
| 查看、启动、停止或重启引擎 | `{"op":"engine_status"}`、`engine_start`、`engine_stop`、`engine_restart` |
| 退出队列 | `{"op":"quit"}` |

- 只有给 `forget` 显式传入 `"deleteFiles":true` 才会尝试永久删除下载文件。删除前会核对文件清单。
- 引擎指令只作用于当前队列。返回 `"blocked":true` 表示仍有下载中或排队的任务，请先暂停，等待状态更新后再操作。
- 任务、原始链接和选项会保存在 `rivulo.db`，避免填入长期凭据。重启时会恢复未完成任务，暂停项等待手动继续。队列不加载桌面偏好。
- 同一队列数据库由一个进程独占。如需同时运行桌面端和独立队列，请为队列设置单独的 `RIVULO_STATE_DIR`。
