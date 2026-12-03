# NiuTV — development notes

> 面向开发者的技术文档（英文）。用户说明见 [README](../README.md)。

Nintendo Switch homebrew (.nro) client for fnOS 飞牛影视, built on
[borealis](https://github.com/xfangfang/borealis) + libmpv + libcurl. See `DESIGN.md`.
Phase 1 (core, mock server, CLI tests, build) and phase 2 (full UI + player) are done. License GPL-3.0.
UI layout follows wiliwili (GPL-3.0); the mpv `VideoView` is ported from VidFox.

## Features

- 登录页 (server / user / password, errors in Chinese), saved token + automatic re-login, back to login when the session is lost.
- 首页 (继续观看 with progress bars, 每个媒体库「最近添加」+「更多」), 媒体库 (library pills, paged poster grid,
  Y sort / X type filter), 搜索 (system keyboard, history), 我的 (观看历史), 设置 (quality, hw decode, auto-next, logout, about).
- 详情页 for movies (cast) and series (season pills + episode grid with progress / watched), 播放 / 继续播放 / 标记已看.
- Player: mpv, resume from the server position, `play/record` every 15 s + on exit / episode change / end,
  auto-next, 原画 via `media/range`, transcoded qualities via `play/play` -> HLS (like the web player),
  audio / subtitle switching (mpv tracks; external subtitles from `subtitle/dl/<guid>`; with transcoding the choice
  re-requests the stream), speed, aspect ratio, episode panel.
- Posters in jpg / png / **webp** (libwebp). Hardware decoding: `auto` on Switch, `auto-safe` on desktop.
- 设置 → 连接诊断: runs the real flow against the server (server info, libraries, items, detail, seasons, play/info, stream,
  play/play transcode, 1 MB range read, image decode) with ✓/✗ and ms per step, and writes it to the log. `tools/cli ... diag` does the same.
- Log: `<datadir>/niutv.log` (rotated at 1 MB): every API call (path, http, code, ms), first 2 KB of failing responses;
  设置 → 详细日志 also logs every response body. Tokens and passwords are never logged.
- Player bottom bar (wiliwili style): focusable seek slider (←/→ seek, A pause, ↑ back to the picture), play/pause, time, and
  选集 / 画质 / 字幕 / 音轨 / 倍速 / 设置 buttons. ↓ on the picture enters the bar while the OSD is visible (otherwise it lowers the volume).
- Loading spinners, error states with retry, empty states; all network work on worker threads with alive guards.

## Gamepad

| Where | Button | Action |
|---|---|---|
| Lists / cards | A / B | open / back |
| 媒体库 | Y / X | sort / type filter |
| Detail | A on the overview | expand text |
| Player | A | pause / resume (shows the OSD) |
| | ← / → | seek ±10 s (hold to repeat) |
| | L / R | seek ±60 s |
| | ZL / ZR | speed down / up |
| | ↑ / ↓ | volume (↓ enters the bottom bar while the OSD is shown) |
| | X | setting panel (画质 / 音轨 / 字幕 / 倍速 / 画面比例) |
| | Y | episode panel |
| | + / − | next / previous episode |
| | B | close panel, or leave (progress saved) |

The OSD hides after 5 s. Desktop keys come from `patches/borealis-desktop-keys.patch` (Enter=A, Esc=B, X, Y, ...).

## Debug / test hooks (desktop)

- `--server HOST:PORT --user U --pass P` logs in at start; `--page login|home|library|search|mine|settings|detail:<guid>|player:<guid>`
  (also `detail:first-movie`, `detail:first-series`, `player:first-movie`, `player:first-episode`); `--query <kw>` runs a search; `-d` debug log.
- `FNTVNX_SCREENSHOT=<png> FNTVNX_SCREENSHOT_DELAY=<s>` saves a frame and exits.
- `FNTVNX_KEYS="down,down,a,wait:800,shot:/tmp/x.png,quit"` scripts gamepad input (keys: up down left right a b x y l r zl zr plus minus;
  `wait:<ms>`, `shot:<png>`, `quit`); `FNTVNX_KEYS_DELAY` (ms) delays the start. `FNTVNX_TRACE=1` logs player load / record events.
- `tools/shot.sh <png> <delay> [args]` wraps all of this (wakes a sleeping display, retries). Screenshots live in `docs/screenshots/`.


## Layout

- `src/core/` pure C++17 + libcurl + nlohmann json (no borealis): `http`, `crypto` (md5/sha256), `fnapi`
  (Authx signing, cookies, login v2 + v1 fallback, 5000 retry, auto re-login on -2), `models`, `config`,
  `image_cache`, `threads`.
- `src/app/` borealis app (placeholder activity, `screenshot.cpp` debug facility, version).
- `tools/mock_server/` fake fnOS server (stdlib Python) that verifies Authx signatures; `make_assets.sh`.
- `tools/cli/` command line driver + `selftest`; `tools/test.sh` runs mock + selftest.
- `library/borealis` submodule (same commit as VidFox, `dd65269`); `patches/` from VidFox.
- `library/ffmpeg-switch` (gitignored): ffmpeg with https/crypto for Switch mpv. Copy it from VidFox:
  `cp -R ../VidFox/library/ffmpeg-switch library/` (or run VidFox's `tools/build_ffmpeg_switch.sh`).
  Must be a copy, not a symlink, so Docker can see it.

## Setup

```bash
git submodule update --init --recursive
git -C library/borealis apply ../../patches/borealis-switch-sockets.patch   # Switch BSD sockets (once)
git -C library/borealis apply ../../patches/borealis-focus-safety.patch    # removeView forgets lastFocusedView (once; already applied)
git -C library/borealis apply ../../patches/borealis-pop-focus.patch       # popActivity moves focus out of the closed page (once; already applied)
git -C library/borealis apply ../../patches/borealis-integrity.patch       # hidden-pointer safety + integrity check twice a second (once; already applied, after the others)
# desktop-keys patch is applied by tools/run_mac.sh
```

## Test (no Switch, no display needed)

```bash
tools/mock_server/make_assets.sh     # posters, backdrops, 60 s test.mp4 (ffmpeg; PIL optional for text)
tools/test.sh                        # starts the mock on a free port, builds tools/cli, runs selftest
```

Manual: `python3 tools/mock_server/server.py` (port 5666, account test / test123), then
`tools/cli/build/niutv_cli [--server 127.0.0.1:5666] login|libs|list <n> [page]|detail <guid>|play <guid>|selftest`.
Mock control endpoints: `/__records`, `/__expire`, `/__reset`, `/__config?v2=0`, `/__flaky?n=2`.

## macOS desktop build

```bash
brew install mpv cmake pkg-config
tools/run_mac.sh [-d] [--server 127.0.0.1:5666 --user test --pass test123]
```

Screenshot (needs an awake display; `tools/shot.sh` handles that):

```bash
NIUTV_HOME=/tmp/fnh FNTVNX_SCREENSHOT=/tmp/shot.png FNTVNX_SCREENSHOT_DELAY=2 \
  build-mac/NiuTV.app/Contents/MacOS/NiuTV
```

`NIUTV_HOME` overrides the data dir (default `~/.niutv`, Switch `sdmc:/switch/NiuTV`).

## Switch build (Docker image `nxzoo-build`)

```bash
docker run --rm -v "$PWD":/src -w /src nxzoo-build bash -c \
 'cmake -B build-switch -DPLATFORM_SWITCH=ON -DUSE_DEKO3D=OFF -DCMAKE_BUILD_TYPE=Release && make -C build-switch -j8 NiuTV.nro'
```

Output `build-switch/NiuTV.nro` -> `sdmc:/switch/NiuTV/`. Run in title (application) mode, not the album applet.

## PS Vita build (experimental)

After wiliwili's PSV port: same code, `PLATFORM_PSV`, borealis' SDL2 + OpenGL ES 2 (PVR_PSP2) driver.

```sh
tools/build_psv.sh        # -> build-psv/NiuTV.vpk (title id NXZO00003)
```

- Toolchain: wiliwili's prebuilt image `xfangfang/wiliwili_psv_builder:latest` (vitasdk, SDL2, PVR_PSP2, libmpv 0.36, FFmpeg, curl on mbedTLS, libwebp, libxml2). It is amd64 only; on Apple Silicon it runs under Rosetta (an occasional `internal compiler error: Segmentation fault` is Rosetta: just run it again).
- Packaging is shared: `psv/nxzoo_psv.cmake` and `psv/template.xml.in` come from `nx-zoo/shared` (`tools/sync-shared.sh`); the LiveArea images in `psv/sce_sys` from `nx-zoo/tools/psv_livearea.py`. The VPK carries `app0:resources` (app resources + borealis fonts) and `app0:module` (the PVR_PSP2 GLES driver borealis loads at start).
- Data: `ux0:data/NiuTV` (log.txt, log_prev.txt as on the Switch).
- Memory: extended mode (`ATTRIBUTE2=12`), `_newlib_heap_size_user` 220 MiB and `sceLibcHeapSize` 24 MiB (the GLES driver allocates from the libc heap), set in `src/app/main.cpp`.
- Platform code is `#ifdef __PSV__`; desktop-only code is `#if !defined(__SWITCH__) && !defined(__PSV__)`. vitasdk's `dirent` has no `d_type` (use `SCE_S_ISDIR(e->d_stat.st_mode)`).
- Video: libmpv's OpenGL render API on GLES 2 (no VAOs / PBOs / `GL_RGBA8`; `nvglCreateImageFromHandleGLES2`), into the same FBO as on the Switch. `hwdec=vita-copy` (the Vita's H.264 decoder), wiliwili's `fbo-format=rgba8` and `video-latency-hacks=yes`. libmpv is 0.36 there: `loadfile <url> <flags> <options>` (no index argument). Expect 480p–720p H.264 to be the practical limit.
- Power: while a video plays, a timer calls `sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT)` every 3 s.
- Online update: the PSV build looks for a `NiuTV.vpk` release asset, downloads it to `ux0:data/NiuTV/` and asks the user to install it with VitaShell (a VPK cannot replace itself).

## Power (Switch)

- `patches/borealis-idle-render.patch` (applied in the tree; re-apply after updating borealis):
  with `Application::setIdleRendering(true)` the main loop draws only when something may have
  changed (input in the last second, a running animation, `Application::requestFrame()`, a
  `brls::sync` task) and at least every 250 ms; otherwise it polls input and sleeps instead of
  redrawing the same picture at 60 fps. Views that move on their own must call
  `Application::requestFrame()` while they do (the video view does on every new mpv frame).
- `src/app/power_log.cpp` (same file in VidFox, NiuTV and Comicat): once a minute a
  `power[state]:` line in the log with battery power from the MAX17050 fuel gauge (mW,
  negative = discharging), charge level and its rate, and UI frames drawn per second.
- Wake state: while a video plays, no dimming or auto-sleep (`appletSetMediaPlaybackState`).

## Playback memory (Switch)

Same pipeline and fix as VidFox (see its README, "Playback memory"): this libmpv has no
nvtegra->GL interop, so `nvtegra-copy` uploads every frame with `glTexSubImage2D`, and Mesa makes
a staging buffer per upload from the malloc heap. In VidFox that fragmented the heap until
playback crashed. Here too: `src/app/heap_pool.cpp` (same file as VidFox) serves aligned
blocks of 256 KiB or more from their own pool, `opengl-pbo=yes`, rejected mpv options are
logged, a frame allocation failure stops playback with a message, and `mem[...]` / `gpupool:`
lines are logged at each load and every minute of playback ("heap grown to" should stay flat,
"sent to the heap" should stay 0).

## NX Zoo shared module (online update, crash reports)

`src/nxzoo/` is a copy of [nx-zoo/shared/nxzoo](https://github.com/wilsonhuangau/nx-zoo/tree/main/shared/nxzoo);
edit it there and run `nx-zoo/tools/sync-shared.sh`. `main.cpp` calls `nxzoo::migrateRenamedApp` (moves the
pre-rename data folder), `nxzoo::init` (crash marker + libnx exception handler), `nxzoo::onWindowReady`
(crash report prompt, daily update check) and `nxzoo::shutdown` (stops transfers, installs a downloaded
update after `romfsExit()`); the settings page adds `nxzoo::settingsCells()`. Crash positions are written as
`app+0x…` offsets: symbolize them against the `.elf` in the release's `*-symbols.zip`.

Desktop screenshots / scripted input: `NXZOO_SCREENSHOT=<png> [NXZOO_SCREENSHOT_DELAY=<s>]` or
`NXZOO_KEYS="down,a,wait:1500,shot:/tmp/x.png,quit" [NXZOO_KEYS_DELAY=<ms>]`.

## Release

`nx-zoo/tools/release.sh <App> [--publish]` builds the NRO in Docker, packages it with the symbols,
LICENSE and THIRD_PARTY.md, and (with `--publish`) tags `v<version>` and creates the GitHub release that the
in-app updater reads. Bump the version in `CMakeLists.txt` and add a `CHANGELOG.md` section first.
