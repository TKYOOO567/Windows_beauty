# 构建说明

只支持在 Windows x64 上构建，产物是 x64 程序。以下版本是官方构建实际使用的版本；更新的版本通常也可以，
但不保证与官方安装包逐字节一致。

## 1. 环境

| 工具 | 官方构建版本 | 说明 |
|---|---|---|
| Windows | 10 / 11 x64 | |
| Visual Studio 2022 Build Tools | MSVC 14.44（cl 19.44.35227） | 安装“使用 C++ 的桌面开发”工作负载，包括 MSVC x64/x86 生成工具、Windows SDK、C++ CMake 工具 |
| Windows SDK | 10.0.26100.0 | 需包含 C++/WinRT 头文件（`cppwinrt/winrt/Windows.Graphics.Capture.h`），材质模块要用 |
| CMake | 3.25 或更高（官方用 4.3.2） | |
| Ninja | 1.13.2 | 或使用 Build Tools 自带的 Ninja |
| PowerShell | Windows PowerShell 5.1 或 PowerShell 7 | 构建材质 DLL、打包脚本 |
| Node.js | 24.x（官方用 24.15.0） | 只用于运行界面测试和重新生成音乐特效包（可选） |
| Inno Setup | 6.x | 只用于生成安装程序（可选） |
| innounp | 任意版本 | 打包脚本用它解开安装包做校验（可选） |

首次配置时 CMake 会从 nuget.org 下载固定版本的 WebView2 SDK（1.0.2903.40，校验 SHA-256），
需要能访问网络；下载后缓存在 `build-artifacts/dependencies/`。如果代理或防火墙导致下载失败
（例如报 `SSL peer certificate ... was not OK`），可以手动下载
`https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.2903.40/microsoft.web.webview2.1.0.2903.40.nupkg`，
改名为 `sdk.zip` 放到 `build-artifacts/dependencies/webview2-1.0.2903.40/`，CMake 会校验它的 SHA-256。
客户端界面使用的第三方源码与资源随仓库提供。在线音乐运行库另有固定版本的 npm 依赖；生成包含该运行库的安装包时，还需要访问 npm、Node.js 下载站以及锁文件记录的上游地址。

## 2. 编译

在 “x64 Native Tools Command Prompt for VS 2022”（或先运行 `vcvars64.bat`）里，进入本仓库根目录：

```bat
chcp 65001
cd native-rebuild
cmake --preset windows-release
cmake --build --preset windows-release
```

`chcp 65001` 让 Ninja 正确识别中文系统下编译器的依赖输出，建议保留。

产物在 `build-artifacts/native-rebuild/release/`（与 `native-rebuild/` 同级）。主要文件：

- `LumeShell.exe`：主程序；`LumeLauncher.exe`：启动器
- `LumeMusicHost.exe`、`LumeIconHost.exe`、`LumeMinimizeHost*.exe`：辅助进程
- `LumeGlass.dll`：材质；`lume-mpv-stream.dll`：mpv 插件
- `ui/`：界面网页资源；`taskbar-runtime/`：任务栏核心

直接运行 `LumeShell.exe` 即可启动。壁纸播放还需要 mpv：把 `mpv.exe`（及其 `d3dcompiler_43.dll`）
放到 `build-artifacts/native-rebuild/wallpaper-runtime/`，或从已安装的 Lume 目录的 `wallpaper-runtime/` 复制。

## 3. 测试

```bat
ctest --preset windows-release
```

界面测试（在 `native-rebuild/ui/` 下）：

```bat
node --test tests/
```

部分测试依赖桌面环境（真实窗口、显卡、Edge），在无桌面的环境中会失败或跳过。

## 4. 生成安装程序（可选）

在线音乐运行库的源码位于 `native-rebuild/music-runtime/`，Folia 适配器原始源码、修改记录和许可保存在其 `vendor/` 下。生成运行库需要官方 Node.js 24.15.0，在 `native-rebuild/` 下运行：

```powershell
.\tools\build-folia-runtime.ps1 -Destination ..\build-artifacts\music-runtime-stage -NodePath 'C:\Program Files\nodejs\node.exe'
```

目标目录须为空。构建脚本使用锁文件安装依赖，生成运行库清单并核对哈希。打包时可以通过 `-MusicRuntimeRoot <运行库目录>` 复用已验证的运行库。

需要 Inno Setup 6 和 innounp。默认在 `%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe` 和 WinGet 的 innounp 位置查找，
也可以用环境变量 `LUME_ISCC`、`LUME_INNOUNP` 指定。还需要上一节提到的 `wallpaper-runtime/mpv.exe`。

打包脚本要求源码在一个干净的 git 工作区里（它记录源码提交号）。在仓库根目录先 `git init` 并提交一次，然后：

```bat
cd native-rebuild
powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\scripts\package-original-pages.ps1 ^
  -IncludeWallpaperValidationRuntime -WallpaperValidationOnly -VerificationMode Quick -OutputDirectory <输出目录>
```

### 在 GitHub Actions 签名与发布

公开发布使用 Azure Artifact Signing 的 **Public Trust** 证书配置。签名密钥由服务在硬件中管理。需要一次性通过身份验证并配置 GitHub OIDC。Azure 对公开信任证书设有地区限制，个人开发者须位于美国或加拿大，组织按 Azure 的支持地区核对。 [Azure 开通条件](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart) · [签名证书信任模型](https://learn.microsoft.com/en-us/azure/artifact-signing/concept-trust-models)

1. 在 Azure 创建 Artifact Signing 账户和 **Public Trust** 证书配置。在 Microsoft Entra 创建应用，向它授予该证书配置范围的 **Artifact Signing Certificate Profile Signer**。在应用的 **Certificates & secrets → Federated credentials** 添加联邦凭据。
2. 发行者填写 `https://token.actions.githubusercontent.com`，受众填写 `api://AzureADTokenExchange`。当前仓库默认采用包含数字 ID 的主题格式，填写 `repo:TKYOOO567@190903274/Windows_beauty@1485578361:environment:release-signing`。仓库的 `release-signing` 环境默认仅允许从 `main` 运行签名。 [GitHub Azure OIDC 配置](https://docs.github.com/en/actions/how-tos/secure-your-work/security-harden-deployments/oidc-in-azure) · [不可变主题格式](https://docs.github.com/en/actions/reference/security/oidc#immutable-subject-claims)
3. 打开仓库的 **Settings → Secrets and variables → Actions → Variables**，填写下表的仓库变量。 [仓库 Actions 变量](https://docs.github.com/en/actions/how-tos/write-workflows/choose-what-workflows-do/use-variables)

| 变量 | 填写内容 |
|---|---|
| `AZURE_CLIENT_ID` | Entra 应用的 Application (client) ID |
| `AZURE_TENANT_ID` | Entra 的 Directory (tenant) ID |
| `AZURE_SUBSCRIPTION_ID` | Artifact Signing 账户所在的订阅 ID |
| `LUME_SIGNING_ENDPOINT` | Azure 账户所在区域的签名 URL，例如 `https://eus.codesigning.azure.net` |
| `LUME_SIGNING_ACCOUNT` | Artifact Signing 账户名称 |
| `LUME_SIGNING_PROFILE` | **Public Trust** 证书配置名称 |
| `LUME_RELEASE_SIGNER_SUBJECT` | 证书的完整 Subject DN，按 Windows 读取到的顺序、大小写及标点填写 |
| `LUME_RELEASE_SIGNER_PROFILE_EKU` | 可选。Azure 证书配置专用的 EKU OID |

发布步骤使用 GitHub 自动生成的 `GITHUB_TOKEN`。它在托管作业结束后失效，最长 6 小时，每次运行自动更新。Azure OIDC 使用联邦凭据，仓库无需保存客户端密码、PFX 或签名私钥。Azure 自动轮换证书，签名使用 RFC 3161 时间戳。发布者身份验证需按 Azure 的有效期续期。 [GitHub 令牌生命周期](https://docs.github.com/en/actions/concepts/security/github_token) · [Azure 证书生命周期](https://learn.microsoft.com/en-us/azure/artifact-signing/concept-certificate-management)

- 补发 `v1.1.11` 时，在 **Actions → Build and sign Windows x64 installer → Run workflow** 中选择 `main`，填写 `release_tag=v1.1.11`。成功后会将 `LUME-1.1.11.exe` 添加到现有的 Release。
- 如需在推送 `v*` 标签时自动签名，先用仓库规则集限制发布标签的创建、更新和删除，仅授权可信的发布维护者，再将 `v*` 标签加入 `release-signing` 环境的部署规则。对首次推送的标签，工作流会生成附带签名安装包的 Release 草稿。安装器、卸载器和项目自身的可执行文件通过签名及安装验证后，发布步骤才可上传。同名附件内容不同时，流程会停止。 [仓库规则集](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-rulesets/about-rulesets)

## 5. 重新生成音乐特效包（可选）

`native-rebuild/ui/music-visualizers/vendor/`、`ui/music-effects/reference/` 等目录里的 `.js`
是由同目录 `source/` 下的原始源码用 esbuild 0.25.12 生成的，生成脚本在 `native-rebuild/ui/tools/`。
直接使用已生成的文件即可构建；要修改特效时：

```bat
set LUME_ESBUILD_PATH=<esbuild 0.25.12 的 node_modules/esbuild 目录>
node tools/extract-music-3d.mjs
node tools/extract-music-3d.mjs --check
```

各目录的 `manifest.json` 记录了所有输入和输出的 SHA-256，`--check` 会逐字节核对。

## 6. 目录结构

| 目录 | 内容 |
|---|---|
| `native-rebuild/apps/` | 各程序入口：shell（主程序）、launcher、music-host 等 |
| `native-rebuild/core/` | 与平台无关的模型与逻辑 |
| `native-rebuild/platform/windows/` | Windows 实现：窗口、壁纸、任务栏、组件、材质、音乐协议 |
| `native-rebuild/ui/` | 设置与音乐界面（WebView2 页面，原生 ES 模块，无需打包） |
| `native-rebuild/music-runtime/` | 在线音乐运行库、固定依赖清单与 Folia 适配器源码 |
| `native-rebuild/vendor/` | 随附的第三方代码与运行时 |
| `native-rebuild/tests/` | 单元测试与打包脚本 |
| `native-rebuild/packaging/` | Inno Setup 安装脚本 |
| `native-rebuild/cmake/` | CMake 模块 |
