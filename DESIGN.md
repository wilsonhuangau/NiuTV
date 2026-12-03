# NiuTV 设计

Nintendo Switch 自制程序（.nro）：飞牛 fnOS「飞牛影视」的第三方客户端。界面参考 wiliwili
（同为 borealis + mpv），构建方式沿用 `~/Projects/switch/VidFox`。

许可证 GPL-3.0（会借用 wiliwili / VidFox 的代码与界面布局，借用处在文件头注明来源）。

## 1. 参考资料（只读，不要改）

| 路径 | 用途 |
|---|---|
| `~/Projects/third-party/fntv-ref/FnTvbox/app/src/main/java/app/fntv/tv/data/FnApi.kt` | **协议的权威参考**（签名、Cookie、登录、各接口、播放 URL）。与 md 文档冲突时以它为准 |
| `~/Projects/third-party/fntv-ref/AniBox` | 另一个直连 API + mpv 的客户端（React/TS + mpv），播放、字幕、音轨的做法 |
| `~/Projects/third-party/fntv-ref/fntv_danmu_all/doc/飞牛影视API文档.md` | 接口字段说明（响应 JSON 结构） |
| `~/Projects/third-party/fntv-ref/FlyNarwhal` | Flutter 客户端，补充参考 |
| `~/Projects/third-party/wiliwili` | UI 参考：`resources/xml/**`、`wiliwili/source/view/**`（VideoView OSD、卡片、RecyclingGrid）、`wiliwili/source/activity/**` |
| `~/Projects/switch/VidFox` | 构建系统（CMake、borealis 子模块、`library/ffmpeg-switch` 带 https 的 ffmpeg、Docker 镜像 `nxzoo-build`、`tools/run_mac.sh`、patches）、mpv 视频视图 `src/app/video_view.cpp` |

## 2. 协议要点（摘自 FnApi.kt，实现前完整读一遍原文件）

- 服务器地址：用户输入 `192.168.x.x:5666` 或完整 URL，规范化为 `http(s)://host:port`，API 前缀 `/v/api/...`。
- 签名：`Authx: nonce=<6位>&timestamp=<ms>&sign=md5(API_KEY_path_nonce_ts_md5(body)_API_SECRET)`，
  POST body 末尾追加 nonce 的细节、GET query 按 key 升序参与签名，照 FnApi.kt。
- 鉴权：`Authorization: <token>` + `Cookie: mode=relay; Trim-MC-token=<token>`，以及 `x-trim-client` 等头。
- 登录：`POST /v/api/v2/user/loginByPassword`（密码 sha256），失败回退旧 `/v/api/v1/login`。
- `code==5000` 重试一次；`code==-2` 会话过期 → 用保存的账号密码自动重登一次，再失败回登录页。
- 浏览：`mediadb/list`、`item/list`（分页 / 排序 / 类型筛选）、`item/{guid}`、`season/list/{guid}`、
  `episode/list/{guid}`、`play/list`（继续观看）、`search/list`、`person/list/{guid}`。
- 播放：`play/info` → media_guid / 续播 ts / 音视频字幕 guid；`stream` → 画质、音轨、字幕、直链；
  原画直放 `GET /v/api/v1/media/range/{media_guid}`（mpv 带上鉴权头）；进度 `play/record`；`item/watched`。
- 图片：`/v/api/v1/sys/img{path}?w=<宽>`。
- 自签 HTTPS：不校验证书（和 FnTvbox 一样）。

## 3. 架构

```
src/core/   纯 C++17 + libcurl，不依赖 borealis，可单独编进命令行测试程序
  http        libcurl 封装（超时、重试、取消、头、二进制下载）
  crypto      md5 / sha256（自带实现，不依赖 mbedtls）
  fnapi       FnApi 客户端：签名、Cookie、登录、全部接口 → 结构体（nlohmann::json 解析）
  models      Library / Item / Season / Episode / PlayInfo / StreamInfo / Quality / Track …
  config      sdmc:/switch/NiuTV/config.json（服务器、用户名、密码、token、画质偏好、解码设置）
  image_cache 封面磁盘缓存 + 内存 LRU，限制并发
  threads     后台线程池，结果回 UI 线程（brls::sync）
src/app/    borealis 界面
resources/  xml、图标、字体、i18n（简体中文）
tools/
  mock_server/  Python 标准库实现的假飞牛服务器（校验 Authx 与 token，见 §6）
  cli/          core 的命令行驱动：login / libs / list / detail / play <guid> 全流程
  run_mac.sh    macOS 桌面版构建运行（需 brew mpv）
```

UI 线程只做界面；所有网络调用在线程池里跑，回调用 `brls::sync` 回主线程，且检查视图是否已销毁
（用 weak/alive 标志，参考 wiliwili 的 `ASYNC_RETAIN` 写法）。

## 4. 界面（照 wiliwili 的布局和观感）

整体：深色主题，强调色用飞牛蓝 `#2F7BFF`（替代 wiliwili 粉），顶部 header（logo + 当前服务器名 + 时间 + 电量），
左侧竖排 tab 栏（wiliwili `main.xml` 的 AppletFrame/TabFrame 样式），右侧内容区。

1. **登录页**：服务器地址、用户名、密码三个输入行（Switch 上调出系统键盘）、「登录」按钮、错误提示。
   启动时有保存的 token 直接进主页；token 失效自动重登。
2. **首页** tab（wiliwili 推荐页的卡片网格）：
   - 「继续观看」横排：卡片带进度条、「第 N 集」副标题。
   - 每个媒体库一行「最近添加」（横排海报，末尾「更多」进入该库）。
3. **媒体库** tab：顶部是媒体库切换（wiliwili 二级 tab 样式），下面海报网格（2:3 海报，标题 + 年份 + 评分角标），
   滚动到底自动加载下一页；Y 键打开排序 / 筛选（最近添加、名称、评分、年份；全部/电影/剧集/未看）。
4. **搜索** tab：搜索框（系统键盘）+ 结果网格 + 搜索历史。
5. **我的** tab：观看历史（play/list）、收藏（若接口支持）、已看完。
6. **设置** tab：服务器信息（版本、地址、用户名）、默认画质（原画 / 各转码档）、硬件解码开关、
   自动连播、进度条缩略显示、退出登录、关于（版本号、构建时间、开源说明）。
7. **详情页**（wiliwili `video_activity.xml` / 番剧页）：背景大图模糊暗化，左海报，右标题、年份、类型、
   时长、评分、简介（可展开）、演职员横排；按钮「播放 / 继续播放 S1E3 12:34」「标记已看」「收藏」。
   剧集：季 tab + 剧集网格（缩略图、集号、标题、进度条 / 已看勾）。
8. **播放器**（wiliwili `VideoView` OSD）：
   - 顶部：返回、标题（剧集为「剧名 S1E3 集名」）、时间。
   - 底部：播放/暂停、进度条（可聚焦拖动）、当前 / 总时长、按钮：画质、音轨、字幕、倍速、选集。
   - 中央：缓冲转圈 + 网速；拖动 / 快进时中间提示「+10s 12:34 / 45:00」。
   - OSD 无操作 5 秒自动隐藏，任意键唤出。
   - 按键：A 暂停/唤出，←/→ ±10s（长按连续），L/R ±60s，ZL/ZR 倍速，↑/↓ 音量，Y 选集面板，
     X 设置面板（画质/音轨/字幕/倍速/画面比例，从右侧滑出，wiliwili `player_setting.xml` 样式），B 退出。
   - 打开时从服务器 ts 续播；每 15 秒和退出、切集、播完时 `play/record`；播完自动下一集（可关）。
   - 原画失败（解码不了 / 码率过高）提示并允许切到转码档。

所有列表都要能纯手柄操作，焦点移动不卡顿；图片异步加载有占位图。

## 5. 构建

- Switch：`nxzoo-build` 镜像即可（含 devkitA64），本项目不需要 Rust。产物 `build-switch/NiuTV.nro`。
- 链接 VidFox 的 `library/ffmpeg-switch`（带 https/crypto 的 ffmpeg）——拷贝或软链接到本项目 `library/`。
- borealis：同 VidFox，`library/borealis` 子模块（xfangfang/borealis），应用 VidFox 的 `patches/`。
- macOS：`tools/run_mac.sh` 构建桌面版用于截图测试。`NIUTV_HOME` 覆盖数据目录，
  `--server/--user/--pass` 命令行参数自动登录，`--page <name>` 直接打开某页面（测试截图用）。
- 部署：`sdmc:/switch/NiuTV/NiuTV.nro`（例如用 Switch 上的 FTP 服务器上传）。

## 6. 测试

1. **mock 服务器** `tools/mock_server/server.py`（仅标准库）：
   - 严格校验 Authx 签名（算法同 FnApi.kt）和 token，签名错返回 `code 5000`，token 错返回 `-2`。
   - 假数据：2 个媒体库（电影 30 部、剧集 12 部，每部 2 季 × 8–12 集），中文标题，PIL-free 生成的海报
     （预先用 ffmpeg 生成若干 PNG/JPG 放 `tools/mock_server/assets/`）。
   - `media/range/{guid}` 支持 HTTP Range，返回 ffmpeg 生成的测试视频（h264+aac，带两条音轨和一条内封字幕，约 60 秒）。
   - 记录 `play/record` 调用，供测试断言。
2. **命令行测试** `tools/cli`：对 mock 跑登录 → 库 → 列表 → 详情 → 季集 → play/info → stream → range 下载前 1MB → record，
   全部断言通过才算过。token 过期重登路径也要测（mock 提供 `/__expire` 让 token 失效）。
3. **macOS 桌面版截图**：每个页面截图给设计者审查 UI。
4. **Switch 真机**：构建 NRO 上传，由用户实机验证。
