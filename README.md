# Lume Desktop

## 1. 项目起源与引用

- **上游项目**是 GitHub 用户 `HloongDev` 维护的 Lume Desktop。本仓库由 `TKYOOO567` 基于上游源码创建并维护。 [上游仓库](https://github.com/HloongDev/Lumedesktop) · [源码快照](SOURCE-REVISION.txt)
- **主要引用**包括 `chthollyphile` 的 Folia Major（音乐界面与可视化）、`XxHuberrr` 的 Mineradio（星河粒子特效）、TranslucentTB 项目（Windows 任务栏效果）和 mpv 项目（动态壁纸播放）。 [Folia Major](https://github.com/chthollyphile/folia-major) · [Mineradio](https://github.com/XxHuberrr/Mineradio) · [TranslucentTB](https://github.com/TranslucentTB/TranslucentTB) · [mpv](https://github.com/mpv-player/mpv) · [第三方组件及许可](THIRD-PARTY.md)

<details>
<summary>开源许可与免责声明</summary>

### 许可

Copyright (C) 2026 Lume 作者

本程序（包括 Lume 作者自己编写的全部代码）按 **GNU Affero General Public License 第 3 版（AGPL-3.0）**
发布，全文见 [`LICENSE`](LICENSE)。第三方组件保留其原有许可，见下文。

你可以按 AGPL-3.0 的条款使用、研究、修改和再分发本程序。本程序不提供任何担保。
AGPL-3.0 第 7 条允许保留商标条款：本授权不包括使用 “Lume” 名称、标志和图标的权利。
分发修改版时，请使用你自己的名称和图标。

程序中包含的第三方组件按各自的许可使用，清单和对应义务见 [`THIRD-PARTY.md`](THIRD-PARTY.md)，
许可原文随代码放在对应目录里（`licenses/`、`*/licenses/`、`*NOTICE*`、`*SOURCES*`）。主要包括：

- Folia Major（AGPL-3.0）：音乐界面的可视化、歌词特效、背景与材质，以及在线音乐协议。
- Mineradio（GPL-3.0）：星河粒子特效（经 Folia 移植）。
- TranslucentTB 2026.1（GPL-3.0）：Windows 11 任务栏核心，源码与 Lume 补丁见
  `native-rebuild/vendor/taskbar-runtime/2026.1/`。
- 以及 Three.js、PixiJS、React、Tiptap、KaTeX、lunar-javascript、OpenCC、nlohmann/json 等宽松许可的库。

不在本仓库里的部分：

- **服务端**（账号、壁纸目录与下载、更新信息）不随客户端分发，不在本源码范围内。客户端连接这些
  服务的地址写在源码里，你可以改成自己的服务。
- **壁纸播放器 mpv**：安装包里的 `wallpaper-runtime/mpv.exe` 是第三方预编译程序（独立进程运行），
  见 `THIRD-PARTY.md` 的 mpv 一节；Lume 自己写的 mpv 插件 `lume-mpv-stream.dll` 的源码在
  `native-rebuild/platform/windows/wallpaper/lume_mpv_stream.cpp`。

### 免责声明

- 本仓库源代码仅供学习、研究与技术交流使用。
- 在线音乐功能仅在用户以**本人的第三方音乐平台账号**登录后，于该账号已有的权限范围内播放内容、读取歌单与歌词，
  仅供个人学习、欣赏使用，不涉及任何商业用途，Lume 亦不以该功能谋取商业利益。
  本项目与相关平台不存在任何合作、授权或从属关系，相关名称与商标归其各自所有者所有。
- 本项目**不提供、也不接受**任何破解、解锁会员、绕过付费、下载或导出受保护内容的功能或代码贡献。
  歌曲、歌词、封面等内容的著作权归其权利人所有。
- 使用第三方服务须遵守该平台的用户协议。因使用本项目导致的账号限制、封禁或其他后果，由使用者自行承担。
- 请勿将本项目用于任何违反法律法规或侵害他人合法权益的用途。基于本项目的修改版本及其使用，由修改者和使用者自行负责。
- 如权利人认为本项目的内容侵犯了其合法权益，请通过 GitHub Issues 联系，我们会在核实后及时处理。
- 本程序按“现状”提供，不提供任何明示或默示的担保，详见 `LICENSE` 第 15、16 条。

</details>

## 2. 使用方法与优化

### 怎么使用

1. 在 Windows 10 或 11（x64）上下载并运行 `v1.1.11` 预发布安装包。 [下载页面](https://github.com/TKYOOO567/Windows_beauty/releases/tag/v1.1.11)
2. 安装后从开始菜单打开 **Windows Beauty**。也可以双击右下角托盘里的 Lume 图标，重新打开主界面。
3. 从主界面开启所需组件，并按需调整 Dock、背景材质和文字颜色。动态壁纸等可选功能的运行库见构建说明。 [构建说明](BUILDING.md)

### 本分支优化了什么

- **组件外观**新增高斯模糊玻璃预设。支持的组件可自定义并保存文字颜色，玻璃材质会按静态壁纸取色，换壁纸后更新。
- **桌面整理**修复部分文件夹图标的黑边，以及图标排列中的异常空位。
- **Dock 点击**修复偶发点击无响应。点击已运行的应用可切回或恢复窗口，再点当前前台应用可将其最小化。
- **置顶与收起**灵动岛和展开的 Dock 显示在普通应用窗口上方。前台应用所在屏幕的 Dock 会自动收起，鼠标移到对应屏幕边缘即可唤出。启用 Dock 时隐藏 Windows 原生任务栏，关闭后恢复。

GitHub Actions 负责 Windows x64 编译，本机流程负责签名与验签。正式签名版待发布。 [构建与签名说明](BUILDING.md)

<details>
<summary>源码目录</summary>

| 入口 | 内容 |
|---|---|
| [`native-rebuild/`](native-rebuild/) | 客户端源码、资源、测试与构建脚本 |
| [`BUILDING.md`](BUILDING.md) | 编译、测试和安装包生成方法 |
| [`THIRD-PARTY.md`](THIRD-PARTY.md) | 第三方组件与许可 |
| [`SOURCE-REVISION.txt`](SOURCE-REVISION.txt) | 本次源码快照版本与来源 |

</details>

## 3. 功能与用途

| 功能 | 用途 |
|---|---|
| 壁纸与玻璃材质 | 更换静态或动态壁纸，调整组件背景效果 |
| Dock 与启动台 | 启动应用、切换窗口、整理常用应用入口 |
| 桌面组件与整理 | 显示时钟、日历、天气、待办和性能信息，集中整理桌面图标 |
| 灵动岛与音乐 | 查看播放信息、控制音乐，显示歌词与可视化效果 |

### 软件展示

![Lume 桌面组件、启动台与 Dock 界面](showcase/lume-desktop-software-overview.png)

![Lume Dock 交互演示](showcase/lume-desktop-dock-motion.gif)

![Lume 桌面界面交互演示](showcase/lume-desktop-wide-motion.gif)
