# Rivulo for Windows 11

Microsoft Store manages installation and updates. In Rivulo, create a task and choose a destination. Review links from the browser or the command line in the desktop app before starting a download. Removing a task keeps the downloaded files unless you explicitly choose to delete them.

## Browser connection

In Extensions, select your browser and choose Install from store or Quick install. Follow the instructions in your browser to finish installing the extension. The local connection uses the Windows app execution alias for rivulo.exe. Automatic handoff is off by default.

Before uninstalling Rivulo, choose Disconnect all browsers, exit the app and then uninstall. Remove the extension separately in your browser. Windows removes the packaged host files on normal uninstall. Per-user registry keys can remain. To remove stale keys, reinstall and launch Rivulo or run `.\rivulo.exe disconnect-msix` from a current Rivulo portable folder under the same Windows account.

## 命令行与卸载

商店负责安装和更新。在终端运行 `rivulo add https://example.org/file.zip` 可将链接发送到桌面端，确认地址和保存位置后才会下载。连接浏览器时，请在「浏览器扩展」选择浏览器和安装方式，再到浏览器中确认安装。

卸载前请先点击「断开所有浏览器」，退出应用后再卸载。浏览器扩展须另行移除。正常卸载会删除包内宿主配置文件，注册项可能保留。可重新安装并启动桌面端，或在同一用户的新版便携版目录运行 `.\rivulo.exe disconnect-msix` 清理失效注册项。

[User guide](https://github.com/FarnaHerry/rivulo/blob/main/docs/user-guide.md) · [Browser setup](https://github.com/FarnaHerry/rivulo/blob/main/docs/browser-extension.md) · [CLI and MCP](https://github.com/FarnaHerry/rivulo/blob/main/docs/cli.md) · [Privacy](https://farnaherry.github.io/rivulo/privacy.html)
