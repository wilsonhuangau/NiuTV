<p align="center">
  <img src="docs/assets/banner.png" alt="NiuTV" width="860">
</p>

<p align="center">
  <a href="https://github.com/wilsonhuangau/NiuTV/releases/latest"><img src="https://img.shields.io/github/v/release/wilsonhuangau/NiuTV?style=flat-square&color=8EAEDC" alt="Latest release"></a>
  <a href="https://github.com/wilsonhuangau/NiuTV/releases"><img src="https://img.shields.io/github/downloads/wilsonhuangau/NiuTV/total?style=flat-square&color=555" alt="Downloads"></a>
  <img src="https://img.shields.io/badge/platform-Nintendo%20Switch-E60012?style=flat-square" alt="Nintendo Switch">
  <a href="LICENSE"><img src="https://img.shields.io/github/license/wilsonhuangau/NiuTV?style=flat-square&color=555" alt="GPL-3.0"></a>
</p>

<p align="center">
  <b>Watch the movies and shows on your fnOS NAS from your Switch</b><br>
  <a href="https://wilsonhuangau.github.io/NiuTV/en/">Website</a> ·
  <a href="https://github.com/wilsonhuangau/NiuTV/releases/latest">Download</a> ·
  <a href="#help">Help</a> ·
  <a href="CHANGELOG.md">Changelog</a> ·
  <a href="https://github.com/wilsonhuangau/NiuTV/issues">Issues</a> ·
  <a href="README.md">中文</a>
</p>

---

NiuTV (牛影) is a Nintendo Switch client (.nro) for the media app (飞牛影视) of [fnOS](https://www.fnnas.com), the 飞牛 NAS system. Log in to the media app on your own NAS to browse your libraries on the Switch, pick up where you left off, and have your watch history synced back to the NAS. The UI follows the style of [wiliwili](https://github.com/xfangfang/wiliwili), and the player is based on [mpv](https://mpv.io), with hardware decoding, original or transcoded quality, multiple audio tracks and subtitles.

> [!NOTE]
> The app's interface is in Chinese.

NiuTV is part of the [NX Zoo](https://wilsonhuangau.github.io/nx-zoo/en/) series, together with the video player **VidFox**, the manga reader **Comicat** and the cloud save service **SaveSquirrel**.

> NiuTV is an unofficial open-source client and is not affiliated with fnOS.

## Screenshots

<p align="center">
  <img src="docs/screenshots/home.jpg" width="49%" alt="Home">
  <img src="docs/screenshots/player.jpg" width="49%" alt="Player">
  <img src="docs/screenshots/library.jpg" width="49%" alt="Library">
  <img src="docs/screenshots/detail.jpg" width="49%" alt="Details">
</p>

<details>
<summary>More screenshots</summary>
<p align="center">
  <img src="docs/screenshots/settings.jpg" width="49%" alt="Settings">
</p>
</details>

<sub>Screenshots use the mock server that ships with the repo (`tools/mock_server`) and generated placeholder posters.</sub>

## Features

- **Login**: enter the NAS address, user name and password; stays logged in and logs in again when the session expires.
- **Home**: Continue Watching (with progress bars) and Recently Added for each library.
- **Libraries**: paged poster wall with genre filters and several sort orders; search (with history); watch history.
- **Details**: cast and crew for movies; season switching for shows, with an episode grid showing progress and watched marks; play / resume / mark as watched.
- **Player**: resumes from the progress stored on the NAS and reports progress every 15 s; auto next episode; original quality (reads the file directly) or transcoded quality (the same HLS as the web app); audio track and subtitle switching (including external subtitles), playback speed, aspect ratio and an episode panel.
- **Bottom control bar**: wiliwili style, with a focusable progress bar and Episodes / Quality / Subtitles / Audio / Speed / Settings buttons.
- **Posters**: jpg / png / webp.
- **Connection check**: Settings → Connection check tests the server, libraries, playback, transcoding and images step by step and shows the time each step took, to help track down problems.
- **Online update**: checks GitHub for new releases, verifies SHA-256, and swaps in the new version when you quit.
- **Crash reports**: after an unexpected exit, upload a report with one tap (server addresses, tokens and other private data removed).

## Install

**Requires**: a Switch running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere); an fnOS NAS with the media app installed, reachable on your LAN or the internet.

1. Download `NiuTV.nro` from [Releases](https://github.com/wilsonhuangau/NiuTV/releases/latest).
2. Copy it to the SD card: `/switch/NiuTV/NiuTV.nro`.
3. **Hold R while launching any game** to open hbmenu in full mode, then start NiuTV.
4. Log in with the server address (for example `192.168.1.100:5666`), user name and password.

> [!IMPORTANT]
> Run it in full mode. Applet mode, opened from the Album, has very little video memory and videos will not play.

If you used FnTVNX before, NiuTV moves its login and cache from `/switch/FnTVNX/` to `/switch/NiuTV/` on first launch and deletes the old `FnTVNX.nro`.

### PS Vita (experimental)

NiuTV also builds for the PS Vita (after wiliwili's PSV port). It has **not been tested on real hardware yet**. You need a hacked Vita (HENkaku / Ensō) with VitaShell.

1. Build `build-psv/NiuTV.vpk` with `tools/build_psv.sh` (not in Releases yet).
2. Copy the VPK to the Vita and install it from VitaShell.
3. Data is kept in `ux0:data/NiuTV`.

<a id="help"></a>
## Help

### Controls

| Where | Button | Action |
|---|---|---|
| Lists / cards | A / B | Open / Back |
| Library | Y / X | Sort / genre filter |
| Details | A on the synopsis | Show full text |
| Player | A | Pause / resume (shows the control bar) |
| | ← / → | Back / forward 10 s (hold to repeat) |
| | L / R | Back / forward 60 s |
| | ZL / ZR | Slower / faster |
| | ↑ / ↓ | Volume (with the control bar shown, ↓ moves to the bottom buttons) |
| | X | Settings panel: quality, audio, subtitles, speed, aspect ratio |
| | Y | Episode panel |
| | + / − | Next / previous episode |
| | B | Close panel or exit player (progress is saved) |

### FAQ

<details>
<summary><b>Login fails?</b></summary>

First make sure the Switch and the NAS are on the same network and that the address includes the port (the media app uses `5666` by default), for example `192.168.1.100:5666`; for HTTPS enter the full address `https://...`. Then open **Settings → Connection check** to see which step fails.
</details>

<details>
<summary><b>Stuttering or poor picture quality?</b></summary>

If your Wi-Fi isn't fast enough, press X in the player and pick a lower transcoded quality; on a good network "Original" looks best. You can also try turning hardware decoding on or off in Settings.
</details>

<details>
<summary><b>Where is the log?</b></summary>

`sdmc:/switch/NiuTV/niutv.log` records every API request; **Settings → Verbose log** records more. Passwords and tokens are never written to the log.
</details>

<details>
<summary><b>How do I update? What does a crash report contain?</b></summary>

NiuTV checks for a new version at most once a day; you can also check by hand under **Settings → Updates & feedback**. Once the download is verified, the new version replaces the old one when you quit. Crash reports are only sent after you tap "Upload": the version, system version, crash location and recent log lines (with passwords, tokens, cookies and the last two parts of IP addresses removed). They are published in this repo's Issues.
</details>

## Building from source

See [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) and [DESIGN.md](DESIGN.md) (in Chinese). The repo ships a mock fnOS media server and a command-line self-test, so you can develop without a NAS: `tools/test.sh`.

## Credits

- [wiliwili](https://github.com/xfangfang/wiliwili) (GPL-3.0): reference for the layout and the player control bar.
- [FnTvbox](https://github.com/lrf1995/FnTvbox) (GPL-3.0), [FlyNarwhal](https://github.com/FNOSP/FlyNarwhal) and [AniBox](https://github.com/FNOSP/AniBox) (AGPL-3.0): reference implementations of the fnOS media API (login, signing, playback).
- [borealis](https://github.com/xfangfang/borealis), [mpv](https://mpv.io), [FFmpeg](https://ffmpeg.org), [curl](https://curl.se), [libwebp](https://chromium.googlesource.com/webm/libwebp), [nlohmann/json](https://github.com/nlohmann/json).

## Disclaimer

NiuTV is an unofficial client. It only connects to your own fnOS NAS and does not provide any video content. This project is not affiliated with fnOS or Nintendo and is for learning and exchange only.

## The NX Zoo series

| | App | Description |
|:---:|---|---|
| <img src="https://raw.githubusercontent.com/wilsonhuangau/VidFox/main/docs/assets/logo.png" width="48"> | [**VidFox**](https://github.com/wilsonhuangau/VidFox/blob/main/README.en.md) (影狐) | Anime, movie and TV player |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/Comicat/main/docs/assets/logo.png" width="48"> | [**Comicat**](https://github.com/wilsonhuangau/Comicat/blob/main/README.en.md) (漫猫) | Manga reader |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/NiuTV/main/docs/assets/logo.png" width="48"> | **NiuTV** (牛影) | Client for fnOS media (飞牛影视) |
| <img src="https://raw.githubusercontent.com/wilsonhuangau/SaveSquirrel/main/docs/assets/logo.png" width="48"> | [**SaveSquirrel**](https://github.com/wilsonhuangau/SaveSquirrel/blob/main/README.en.md) (囤囤鼠) | Self-hosted cloud saves and play-time stats |

## License

[GPL-3.0](LICENSE).
