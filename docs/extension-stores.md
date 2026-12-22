# Rivulo 浏览器扩展提交指南

Chrome 商店条目 ID 为 `ekiigopgflgldpmhahaekgaikohpkmop`，已加入 0.1.3 桌面端的本机通信白名单。Chrome 和 Chromium 共用已公开的 [Chrome 应用商店条目](https://chromewebstore.google.com/detail/ekiigopgflgldpmhahaekgaikohpkmop)。后续更新沿用这个条目。请勿把密码、验证码、签名密钥或开发者令牌放入仓库、Issue 或聊天。

## Chrome 商店更新

运行 `python scripts/package.py --store`，进入[开发者控制台](https://chrome.google.com/webstore/devconsole/)的原 Rivulo 条目，在「软件包」中上传 `target/store/Rivulo-<扩展版本>-browser-extension.zip`。核对权限、隐私说明和审核测试步骤后提交审核。可勾选审核通过后自动发布。[更新指南](https://developer.chrome.com/docs/webstore/update)

## 首次注册

| 渠道 | 操作 | 记录的信息 |
| --- | --- | --- |
| Chrome | 登录长期使用的 Google 账号，开启[两步验证](https://developer.chrome.com/docs/webstore/program-policies/two-step-verification)，进入[开发者控制台](https://chrome.google.com/webstore/devconsole/)，按[注册指引](https://developer.chrome.com/docs/webstore/register/)填写邮箱、接受协议、支付页面所示的一次性注册费。点击新建条目并上传 browser ZIP，保存草稿。 | 在软件包页记录 32 位公开条目 ID，核对[商店公钥](https://developer.chrome.com/docs/extensions/reference/manifest/key) |
| Edge | 按[注册说明](https://learn.microsoft.com/en-us/microsoft-edge/extensions/publish/create-dev-account)使用 Microsoft 账号登录 [Partner Center](https://partner.microsoft.com/dashboard/microsoftedge/overview)，加入 Microsoft Edge 扩展开发者计划，选择个人或组织，填写发布者资料并完成验证。扩展计划免注册费。新建扩展，上传同一个 browser ZIP。 | 记录[商店扩展 ID](https://learn.microsoft.com/en-us/microsoft-edge/extensions/developer-guide/native-messaging)，勿混用产品编号 |
| Firefox | 在 [AMO 开发者中心](https://addons.mozilla.org/developers/)使用 Mozilla 账号登录，完成邮箱和双重验证，接受开发者协议。按[提交指引](https://extensionworkshop.com/documentation/publish/submitting-an-add-on/)选择在 addons.mozilla.org 公开分发，上传 firefox ZIP，选桌面平台。 | 保留 rivulo@farnaherry.github.io，记录分配的公开条目路径 |

初次注册仅需分享公开条目 ID 即可调整桌面端。开发者后台若未分配 ID，先保存草稿并检查软件包、预览或发布者页面。首次审核时提供能识别商店 ID 的桌面测试版。不要向审核员发送私人登录信息。

## 安装包和发布顺序

桌面端使用 `mcpp.toml` 的版本。Chrome、Edge 和 Chromium 共用 `extension/manifest.json` 的版本，Firefox 使用 `extension/manifest.firefox.json` 的版本。只改桌面端时保留两份清单，不重复提交商店。共享脚本、翻译或图标有改动时更新受影响的两份清单，仅单个平台有改动时只更新该平台清单。

桌面安装包继续附带兼容的离线扩展。扩展 ZIP 的文件名使用各自清单的版本。桌面 CI 生成商店草稿供测试，不会自动上传到商店。连接检查用 `ping` 返回的 `protocol` 判断兼容性，仅在通信不再向后兼容时调整协议版本。

只打包离线扩展时运行 `python scripts/package.py --extensions`，输出在 `target/extensions/`。离线打包和商店打包均无需先构建桌面端。下载页展示最新桌面正式版随附的离线扩展，按包内清单校验各自版本。

1. 在根目录运行 `python scripts/package.py --store`。输出在 `target/store/`。只上传对应的内层扩展 ZIP。browser 包供 Chrome 和 Edge 共用，已移除开发用 key。firefox 包仅供 AMO。完整源文件位于 extension/，无压缩混淆、构建依赖或远程脚本。不要上传桌面安装程序或整套材料。
2. `src/app/desktop.cppm` 已配置 chromeId，取得 Edge 的扩展 ID 后再配置 edgeId。保留离线版 origin。未上架的平台保持相应的 storesLive 项为 false。编译桌面端，在侧栏「浏览器扩展」中为对应浏览器重新执行快速安装以刷新本地通信清单。命令行工具 scripts/register_host.py 支持同时列出多个已核验 ID，写入时覆盖旧清单。不要使用通配符。
3. 公开提供与本次改动匹配的桌面版本、源代码和隐私说明。原始 v0.1.2 不包含全部功能。建议给审核员提供直接可下载的测试版，确保各平台安装后能注册对应 ID。确认隐私网址可访问。扩展版本更新后重新生成 ZIP 和测试材料。
4. 使用下方资料完成各平台信息、权限、网站、支持、隐私和测试说明。对照真实行为复核所有声明再提交。浏览器商店包和离线包避免同时启用。仅在商店批准并验证公开链接后填写 firefoxSlug，并按 Chrome、Edge、Chromium、Firefox 顺序启用 storesLive 中相应的开关。Chromium 复用 Chrome 条目。再次验证更新和离线安装。
5. 提交前执行 `node tests/extension.cjs`、`python -B tests/extension_release.py` 和桌面测试。将文件名中的 `<版本>` 换成 Firefox 扩展版本后执行 `npx --yes addons-linter@10.18.0 target/store/Rivulo-<版本>-firefox-extension.zip`。Linux CI 使用真实 Chrome for Testing。另在真实 Firefox 桌面 140+ 和 Edge 以全新配置复测。Android 未列为目标，检查器可能仍报告 Android 142 才支持的数据声明字段。

## 商店内容

- 名称为 Rivulo。网站为 https://farnaherry.github.io/rivulo/ 。[支持与反馈](https://github.com/FarnaHerry/rivulo/issues) · [扩展隐私说明](https://farnaherry.github.io/rivulo/privacy.html)
- 分类建议选择下载管理或生产力。支持语言为简体中文、英文。仅面向安装了 Rivulo 的桌面浏览器。联系邮箱使用开发者账号已验证的支持邮箱。
- 中文简述　将浏览器下载交给本机 Rivulo，确认文件名和目录，也可跳过一次或排除指定网站。
- English summary　Send downloads to the local Rivulo desktop app, choose a name and folder, skip once or exclude sites.

### 中文介绍

在浏览器里点击下载，在独立窗口选择文件名和保存位置。你可以选择用 Rivulo 下载，也可以交还浏览器。开启自动接管后，扩展在点击时识别明确的下载链接，其他下载尝试暂停等待确认。关窗、Esc 或两分钟未确认即取消。只有选择「用浏览器下载」才会交还浏览器。扩展只清理本次由它取消的下载记录。

点「嗅探当前页」按需查找网页中的音视频、文件和图片，选择「下载」后在本机确认。扫描结果仅在面板中临时显示。

点击扩展图标检查连接、跳过下一次下载或排除网站。也可粘贴网址，或右键点击网页链接发送给 Rivulo。扩展将完整链接、建议文件名和已知大小传给本机应用。自动接管默认关闭，排除隐私窗口。需要登录、表单提交或含有敏感令牌的下载建议留在浏览器。

需要另行安装 Rivulo 桌面端并在侧栏「浏览器扩展」中配置本机连接。已经从商店安装的用户不需要再加载离线副本。

### English description

Choose a filename and folder in a separate Rivulo window or leave the download with your browser. With automatic capture enabled, the extension intercepts recognizable file links on click and tries to pause other downloads. Closing the window, pressing Esc or waiting two minutes cancels. Choose Use browser to start or resume a browser download. The extension clears only the download entry it cancelled for this request.

Choose Scan page to find media, files and images on the current page. Results stay in the popup. Choose Download to review a selected link on this computer.

Check the connection, skip the next download or exclude sites from the toolbar. You can also paste a URL or right-click a link to send it manually. The extension passes the complete link, suggested filename and known size to the desktop app on this computer. Automatic capture is off initially and excludes private windows. Keep sensitive, form-based and session-dependent downloads in your browser.

Requires a separate Rivulo desktop installation. Configure the local connection under Extensions in the sidebar. Do not load the unpacked copy alongside the store version.

### Firefox 独有补充 / Firefox only

可按 HTTPS 主机授予可选权限，在保存前检查直接导航的附件响应。网站权限可随时撤销。Optional access to individually selected HTTPS hosts lets Rivulo check top-level attachment responses before saving. Revoke access in the popup.

## 权限与披露

单一用途为在用户选择的浏览器和本机 Rivulo 之间交接下载。Single purpose: hand off user-selected downloads to the local Rivulo app.

| 权限 | 审核理由 |
| --- | --- |
| downloads | Detect eligible downloads, pause them, check that the original is still held, then cancel or resume that exact item. Clear its cancelled entry by ID. Start a browser download when requested or when the host is unavailable before handoff. |
| HTTP(S) content script | Identify user clicks on explicit download links in top-level pages with capture enabled. On explicit Scan page requests, list media, image and file URLs from the current page and resource timing entries. Only a selected URL goes to the desktop. No remote code. |
| nativeMessaging | Contact the local Rivulo host for connection checks, manual sending, startup and confirmation. |
| contextMenus | Offer a user-initiated action on HTTP(S) links. |
| storage | Keep capture consent, exclusions, last result and a single-use bypass locally. |
| Firefox 可选 webRequest、webRequestBlocking 及用户选择的 HTTPS 主机 | Check the status, method and attachment metadata for authorized top-level requests. Hold the original response until the desktop decides. No cookie forwarding. |

对照[Chrome 披露要求](https://developer.chrome.com/docs/webstore/program-policies/user-data-faq)、[Edge 表单](https://learn.microsoft.com/en-us/microsoft-edge/extensions/publish/publish-extension)和[Mozilla 数据分类](https://extensionworkshop.com/documentation/develop/firefox-builtin-data-consent/)填写。浏览器访问记录、下载活动、网页链接和相关元数据可能含个人信息。完整 URL 的查询参数可能含临时授权信息。按实际处理范围确认认证信息类别，不要仅因发往本机就选择不传输。无广告、分析、远程代码或数据出售。

## Reviewer notes

1. Install the matching Rivulo desktop build supplied with the submission. No account or payment is required. Open Extensions from the sidebar, choose your browser and register the native host via Quick install. Ignore the unpacked loading instructions if the review extension is already installed.
2. Open the extension, check its connection and enable automatic capture. Use a normal desktop browsing window. Click an ordinary public file, for example the ZIP download of the Rivulo repository on GitHub. In the separate window choose Use browser and check that the browser downloads once.
3. Repeat and choose Start download. Check that the desktop receives one task and there is no new browser download entry. Close a new confirmation to cancel. Downloads detected late may appear briefly before their cancelled entry is cleared. Repeat with a duplicate name and check the original file stays intact.
4. Try the one-time bypass, exclusions, a private window and turning capture off. Manual links should still be queued for desktop review in a normal window. Exit Rivulo, then try an eligible download with capture enabled to test automatic startup.
5. Disable automatic capture. On a regular web page with media or file links, choose Scan page. Select a file and press Download. Confirm that Cancel closes the desktop prompt without downloading. This uses the existing top-level content script and requires no extra permission.
6. On Firefox only, optionally authorize an HTTPS file host in the popup, then open a direct attachment on that host in a top-level tab. Test all three decisions, revoke access and try again. A file that requires cookies or a POST body may need to stay in the browser.
