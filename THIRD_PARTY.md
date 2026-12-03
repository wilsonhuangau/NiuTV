# 第三方组件与许可证

牛影（NiuTV）以 [GPL-3.0](LICENSE) 发布。它包含、链接或参考了下列开源项目，感谢这些项目的作者。

### 参考

| 项目 | 许可证 | 关系 |
|---|---|---|
| [wiliwili](https://github.com/xfangfang/wiliwili) | GPL-3.0 | 界面布局、播放器底部控制栏、退出流程参考 |
| [FnTvbox](https://github.com/lrf1995/FnTvbox) | GPL-3.0 | 飞牛影视接口（登录、Authx 签名、播放）的主要参考 |
| [FlyNarwhal](https://github.com/FNOSP/FlyNarwhal)、[AniBox](https://github.com/FNOSP/AniBox) | AGPL-3.0 | 飞牛影视接口参考 |
| [fntv_danmu_all](https://github.com/jimboo7339/fntv_danmu_all) | GPL-3.0 | 飞牛影视接口参考 |
| [影狐 VidFox](https://github.com/wilsonhuangau/VidFox) | GPL-3.0 | mpv 播放视图、borealis 补丁（同一作者） |

### 播放与网络

| 组件 | 许可证 | 用途 |
|---|---|---|
| [mpv](https://mpv.io)（libmpv） | GPL-2.0-or-later（与 GPL 版 FFmpeg 一起使用） | 视频播放 |
| [FFmpeg](https://ffmpeg.org) 7.1（影狐 `tools/build_ffmpeg_switch.sh` 构建，启用 `--enable-gpl --enable-version3`） | GPL-3.0 | 解码、HLS、https 协议 |
| [dav1d](https://code.videolan.org/videolan/dav1d)、[libass](https://github.com/libass/libass)、[FreeType](https://freetype.org)、[FriBidi](https://github.com/fribidi/fribidi) | BSD-2 / ISC / FTL / LGPL-2.1 | 解码与字幕 |
| [curl](https://curl.se)（devkitPro portlibs） | curl 许可证（MIT 类） | HTTP |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | Apache-2.0 | TLS |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) | BSD-3-Clause | WebP 海报 |
| [stb_image](https://github.com/nothings/stb) | MIT / 公有领域 | JPEG / PNG 解码 |

### 界面（borealis 及其内置库）

| 组件 | 许可证 | 用途 |
|---|---|---|
| [borealis](https://github.com/xfangfang/borealis)（xfangfang 分支，含本仓库 `patches/` 中的修改） | Apache-2.0 | 界面框架，git 子模块 |
| [NanoVG](https://github.com/memononen/nanovg)（deko3d / Switch 移植） | zlib | 矢量绘图 |
| [Yoga](https://github.com/facebook/yoga) | MIT | Flexbox 布局 |
| [{fmt}](https://github.com/fmtlib/fmt) | MIT | 字符串格式化 |
| [TinyXML-2](https://github.com/leethomason/tinyxml2) | zlib | XML 布局文件 |
| [nlohmann/json](https://github.com/nlohmann/json) 3.12 | MIT | JSON |
| [tweeny](https://github.com/mobius3/tweeny) | MIT | 动画缓动 |
| [libromfs](https://github.com/WerWolv/libromfs) | MIT | 桌面版资源打包 |
| [glad](https://github.com/Dav1dde/glad) | MIT / 公有领域 | OpenGL 加载 |
| [switch-libpulsar](https://github.com/p-sam/switch-libpulsar) | MIT | 系统音效 |
| [libretro-common](https://github.com/libretro/libretro-common) | MIT | 工具函数 |
| [GLFW](https://www.glfw.org) / [SDL](https://www.libsdl.org)（仅桌面版） | zlib | 窗口与输入 |

### Switch 平台

| 组件 | 许可证 | 用途 |
|---|---|---|
| [libnx](https://github.com/switchbrew/libnx) | ISC | Switch 系统接口 |
| [devkitPro / devkitA64](https://devkitpro.org) 工具链与 portlibs | 各自许可证 | 构建 |

### 其他

| 组件 | 许可证 | 用途 |
|---|---|---|
| [Noto Sans SC](https://fonts.google.com/noto/specimen/Noto+Sans+SC) | SIL OFL 1.1 | 内置中文字体，见 `resources/font/OFL-NotoSansSC.txt` |
| [Material Icons](https://github.com/google/material-design-icons) | Apache-2.0 | 图标字体，见 `resources/material/LICENSE.txt` |
| [Mozilla CA 证书列表](https://curl.se/docs/caextract.html) | MPL-2.0 | `resources/nxzoo/cacert.pem`，在线更新与崩溃报告校验 HTTPS |
| NX Zoo 共享模块（`src/nxzoo/`，来自 [nx-zoo](https://github.com/wilsonhuangau/nx-zoo)） | MIT | 在线更新、崩溃报告 |

各组件的完整许可证文本见其项目主页或本仓库中随附的文件。如有遗漏，欢迎提 Issue。
