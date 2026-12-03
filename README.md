<p align="center">
  <img src="docs/assets/banner.png" alt="牛影 NiuTV" width="860">
</p>

<p align="center">
  <a href="https://github.com/wilsonhuangau/NiuTV/releases/latest"><img src="https://img.shields.io/github/v/release/wilsonhuangau/NiuTV?style=flat-square&color=8EAEDC&label=%E6%9C%80%E6%96%B0%E7%89%88%E6%9C%AC" alt="最新版本"></a>
  <a href="https://github.com/wilsonhuangau/NiuTV/releases"><img src="https://img.shields.io/github/downloads/wilsonhuangau/NiuTV/total?style=flat-square&color=555&label=%E4%B8%8B%E8%BD%BD" alt="下载量"></a>
  <img src="https://img.shields.io/badge/%E5%B9%B3%E5%8F%B0-Nintendo%20Switch-E60012?style=flat-square" alt="Nintendo Switch">
  <a href="LICENSE"><img src="https://img.shields.io/github/license/wilsonhuangau/NiuTV?style=flat-square&color=555&label=%E8%AE%B8%E5%8F%AF%E8%AF%81" alt="GPL-3.0"></a>
</p>

<p align="center">
  <b>在 Switch 上看飞牛 NAS 里的电影和剧集</b><br>
  <a href="https://wilsonhuangau.github.io/NiuTV/">官网</a> ·
  <a href="https://github.com/wilsonhuangau/NiuTV/releases/latest">下载</a> ·
  <a href="#使用帮助">使用帮助</a> ·
  <a href="CHANGELOG.md">更新日志</a> ·
  <a href="https://github.com/wilsonhuangau/NiuTV/issues">问题反馈</a> ·
  <a href="README.en.md">English</a>
</p>

---

牛影是 [飞牛私有云 fnOS](https://www.fnnas.com) 「飞牛影视」的 Nintendo Switch 客户端（.nro）。登录自己 NAS 上的飞牛影视，就能在 Switch 上浏览媒体库、接着上次的进度播放，观看记录会同步回 NAS。界面风格参考 [wiliwili](https://github.com/xfangfang/wiliwili)，播放器基于 [mpv](https://mpv.io)，支持硬件解码、原画和转码画质、多音轨和字幕。

牛影属于 [NX Zoo](https://wilsonhuangau.github.io/nx-zoo/) 系列，同系列还有影视播放器 **影狐**、漫画阅读器 **漫猫** 和云存档 **囤囤鼠**。

> 牛影是第三方开源客户端，与飞牛（fnOS）官方无关。

## 截图

<p align="center">
  <img src="docs/screenshots/home.jpg" width="49%" alt="首页">
  <img src="docs/screenshots/player.jpg" width="49%" alt="播放器">
  <img src="docs/screenshots/library.jpg" width="49%" alt="媒体库">
  <img src="docs/screenshots/detail.jpg" width="49%" alt="详情">
</p>

<details>
<summary>更多截图</summary>
<p align="center">
  <img src="docs/screenshots/settings.jpg" width="49%" alt="设置">
</p>
</details>

<sub>截图使用仓库自带的模拟服务器（`tools/mock_server`）和生成的示意海报。</sub>

## 功能特性

- **登录**：填写 NAS 地址、用户名和密码，记住登录状态，会话过期时自动重新登录。
- **首页**：继续观看（带进度条），每个媒体库的「最近添加」。
- **媒体库**：海报墙分页浏览，按类型筛选、多种排序；搜索（带历史记录）；观看历史。
- **详情页**：电影显示演职员；剧集按季切换，剧集网格显示进度和已看标记；播放 / 继续播放 / 标记已看。
- **播放器**：从 NAS 上的进度继续播放，每 15 秒回传进度；自动下一集；原画（直接读取文件）或转码画质（与网页版相同的 HLS）；切换音轨和字幕（含外挂字幕）、倍速、画面比例、选集面板。
- **底部控制栏**：wiliwili 风格，可聚焦的进度条和 选集 / 画质 / 字幕 / 音轨 / 倍速 / 设置 按钮。
- **海报**：支持 jpg / png / webp。
- **连接诊断**：设置 → 连接诊断，一步步检测服务器、媒体库、播放、转码和图片，显示每步耗时，方便排查问题。
- **在线更新**：自动检查 GitHub 最新版本，下载后校验 SHA-256，退出时自动替换。
- **崩溃报告**：意外退出后可一键上传报告（去掉了地址、令牌等隐私信息）。

## 安装

**需要**：已运行 [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) 的 Switch；局域网或公网能访问的飞牛 fnOS（已安装飞牛影视）。

1. 在 [Releases](https://github.com/wilsonhuangau/NiuTV/releases/latest) 下载 `NiuTV.nro`。
2. 复制到 SD 卡：`/switch/NiuTV/NiuTV.nro`。
3. **按住 R 键启动任意游戏**，进入 hbmenu（完整模式），再打开牛影。
4. 输入服务器地址（例如 `192.168.1.100:5666`）、用户名和密码登录。

> [!IMPORTANT]
> 请在完整模式下运行。从相册进入的小程序模式显存很少，视频无法播放。

以前用过 FnTVNX 的话，第一次启动时牛影会把 `/switch/FnTVNX/` 里的登录信息和缓存移到 `/switch/NiuTV/`，并删掉旧的 `FnTVNX.nro`。

### PS Vita 版（实验性）

牛影也能编译成 PS Vita 版（参照 wiliwili 的 PSV 移植），**还没在真机上测试过**。需要已破解（HENkaku / Ensō）并装了 VitaShell 的 Vita。

1. 用 `tools/build_psv.sh` 编译出 `build-psv/NiuTV.vpk`（暂时没有放进 Releases）。
2. 把 VPK 复制到 Vita，在 VitaShell 里打开安装。
3. 数据保存在 `ux0:data/NiuTV`。

## 使用帮助

### 按键

| 位置 | 按键 | 作用 |
|---|---|---|
| 列表 / 卡片 | A / B | 打开 / 返回 |
| 媒体库 | Y / X | 排序 / 类型筛选 |
| 详情 | 在简介上按 A | 展开全文 |
| 播放器 | A | 暂停 / 继续（显示控制栏） |
| | ← / → | 后退 / 前进 10 秒（按住连续） |
| | L / R | 后退 / 前进 60 秒 |
| | ZL / ZR | 减速 / 加速 |
| | ↑ / ↓ | 音量（控制栏显示时 ↓ 进入底部按钮） |
| | X | 设置面板：画质、音轨、字幕、倍速、画面比例 |
| | Y | 选集面板 |
| | + / − | 下一集 / 上一集 |
| | B | 关闭面板或退出播放（自动保存进度） |

### 常见问题

<details>
<summary><b>登录失败？</b></summary>

先确认 Switch 和 NAS 在同一个网络，地址里带上端口（飞牛影视默认 `5666`），例如 `192.168.1.100:5666`；用 HTTPS 时填完整地址 `https://...`。然后打开 **设置 → 连接诊断** 看哪一步失败。
</details>

<details>
<summary><b>卡顿或者画质不好？</b></summary>

无线网络不够快时，在播放器里按 X 选择较低的转码画质；网络好的话用「原画」最清晰。也可以在设置里打开或关闭硬件解码试试。
</details>

<details>
<summary><b>日志在哪里？</b></summary>

`sdmc:/switch/NiuTV/niutv.log` 记录每个接口请求；**设置 → 详细日志** 会记录更多内容。日志不会写入密码和令牌。
</details>

<details>
<summary><b>怎么更新？崩溃报告会上传什么？</b></summary>

牛影每天最多检查一次新版本，也可以在 **设置 → 更新与反馈** 手动检查；下载并校验通过后，退出即换成新版本。崩溃报告只在你点「上传」后发送：版本号、系统版本、崩溃位置和最近的日志（去掉了密码、令牌、Cookie 和 IP 后两段），会公开发布在本仓库的 Issues 里。
</details>

## 从源码构建

见 [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) 和 [DESIGN.md](DESIGN.md)。仓库自带模拟的飞牛影视服务器和命令行自测，不需要 NAS 也能开发：`tools/test.sh`。

## 致谢

- [wiliwili](https://github.com/xfangfang/wiliwili)（GPL-3.0）：界面布局与播放器控制栏参考。
- [FnTvbox](https://github.com/lrf1995/FnTvbox)（GPL-3.0）、[FlyNarwhal](https://github.com/FNOSP/FlyNarwhal) 与 [AniBox](https://github.com/FNOSP/AniBox)（AGPL-3.0）：飞牛影视接口（登录、签名、播放）的参考实现。
- [borealis](https://github.com/xfangfang/borealis)、[mpv](https://mpv.io)、[FFmpeg](https://ffmpeg.org)、[curl](https://curl.se)、[libwebp](https://chromium.googlesource.com/webm/libwebp)、[nlohmann/json](https://github.com/nlohmann/json)。

## 免责声明

牛影是第三方客户端，只连接你自己的飞牛 NAS，不提供任何影视内容。本项目与飞牛（fnOS）和任天堂没有任何关系，仅供学习交流。

## NX Zoo 系列

| | 软件 | 简介 |
|:---:|---|---|
| <img src="https://raw.githubusercontent.com/wilsonhuangau/VidFox/main/docs/assets/logo.png" width="48"> | [**影狐 VidFox**](https://github.com/wilsonhuangau/VidFox) | 动漫、电影、电视剧播放器 |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/Comicat/main/docs/assets/logo.png" width="48"> | [**漫猫 Comicat**](https://github.com/wilsonhuangau/Comicat) | 漫画阅读器 |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/NiuTV/main/docs/assets/logo.png" width="48"> | **牛影 NiuTV** | 飞牛影视 fnOS 客户端 |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/SaveSquirrel/main/docs/assets/logo.png" width="48"> | [**囤囤鼠 SaveSquirrel**](https://github.com/wilsonhuangau/SaveSquirrel) | 自托管云存档与游戏时长统计 |

## 许可证

[GPL-3.0](LICENSE)。
