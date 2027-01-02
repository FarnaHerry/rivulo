# Code signing policy

Rivulo releases through v0.1.18 for Windows are unsigned. The project is preparing to apply for the free open-source signing program. The following attribution will apply **only after approval and to verified signed releases**.

> Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

## Roles and scope

- Author, reviewer and signing approver for this single-maintainer project: [FarnaHerry](https://github.com/FarnaHerry). Outside contributions require maintainer review. GitHub and SignPath access require MFA.
- The maintainer must review the commit, version and build origin and approve each signing request individually. Only builds from this repository's [Windows signing workflow](../.github/workflows/windows-sign.yml) on `main` are eligible.
- Signing covers Rivulo's desktop executable, installer wizard, MSI, bundled WiX Burn engine and final installer. The portable ZIP includes the same desktop executable. Third-party files such as aria2-next retain their upstream bytes.
- [Privacy policy for the desktop app and browser extension](https://farnaherry.github.io/rivulo/privacy.html#en) · [Uninstall instructions](user-guide.md#windows) · [SignPath Foundation terms](https://signpath.org/terms)

## 启用 Windows 签名

1. 项目维护者通过 [SignPath Foundation](https://signpath.org/apply) 申请。获批后，按[官方指引](https://docs.signpath.io/trusted-build-systems/github)仅为本仓库授权 GitHub 连接器。限定可信来源为本仓库 `main` 的 `windows-sign.yml`，要求逐次人工审批和时间戳。
2. 将 [四份 XML](../packaging/windows/signpath/) 分别导入 SignPath，配置名取文件名去掉 `.xml`。工作流传入 `mcpp.toml` 中的版本。主程序资源中的产品名为小写 `rivulo`。MSI 限定摘要中的主题和作者，另在 Windows 校验产品名和版本。启用前在服务端验证这些模板。
3. 创建仅允许 `main` 部署的 GitHub Environment `windows-signing`。将仅有提交权限的令牌存入该环境的 Secret `SIGNPATH_API_TOKEN`。配置环境变量 `SIGNPATH_ORGANIZATION_ID`、`SIGNPATH_PROJECT_SLUG`、`SIGNPATH_SIGNING_POLICY_SLUG`、`SIGNPATH_PUBLISHER`。最后一项取获批证书的 SimpleName，须与实际发布者完全一致。不要把令牌或私钥放入仓库。
4. 在 Actions 手动运行 `Sign Windows release`。确认提交与待发布版本一致，按顺序审批 `rivulo-app`、`rivulo-msi`、`rivulo-burn`、`rivulo-setup`。每次等待上限 30 分钟。签名失败、缺少时间戳、文件清单或版本不符时停止，不发布中间产物。
5. 核对运行日志中的 SHA-256 和静默安装、启动、卸载结果。仅取同一成功运行的 `Rivulo-<版本>-windows-x86_64-signed`（CI 归档名） 中的安装包及便携包。再次检查安装包及解压出的 `rivulo.exe` 的数字签名。工作流不会自动创建 Release。
6. 首次签名成功后更新本页、README、使用指南及下载页的签名状态。发行说明中加入 [Code signing policy](https://github.com/FarnaHerry/rivulo/blob/main/docs/code-signing.md) 链接。历史未签名版本保留原始文件及校验值。
