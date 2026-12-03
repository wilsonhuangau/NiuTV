#include "core/diag.hpp"

#include <chrono>

#include "core/image_decode.hpp"
#include "core/log.hpp"

namespace fn {

namespace {

struct Ctx {
    std::vector<Library> libs;
    MediaItem firstItem, series;
    std::vector<MediaItem> episodes;
    PlayInfo pi;
    StreamInfo si;
    std::string playItemGuid;
    bool failedBase = false;  // a step everything else depends on failed
};

}  // namespace

std::vector<DiagStep> runDiagnostics(FnClient& c, const std::function<void(const DiagStep&)>& onStep) {
    std::vector<DiagStep> out;
    Ctx x;
    log::info("diagnostics: start, server " + c.server());

    auto step = [&](const std::string& name, bool needsBase, const std::function<std::string()>& fn) {
        DiagStep s;
        s.name = name;
        auto t0 = std::chrono::steady_clock::now();
        if (needsBase && x.failedBase) {
            s.skipped = true;
            s.message = "跳过（前面的步骤失败）";
        } else {
            try {
                s.message = fn();
                s.ok = true;
                if (s.message.rfind("跳过", 0) == 0) {
                    s.skipped = true;
                    s.ok = false;
                }
            } catch (const FnError& e) {
                s.message = e.what();
                if (!e.detail.empty() && e.detail != e.what()) s.message += "（" + e.detail + "）";
            } catch (const std::exception& e) {
                s.message = std::string("出错：") + e.what();
            }
        }
        s.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        log::info(std::string("diagnostics: ") + (s.ok ? "OK   " : s.skipped ? "SKIP " : "FAIL ") + name + " - " + s.message + " (" +
                  std::to_string(s.ms) + " ms)");
        out.push_back(s);
        if (onStep) onStep(s);
        return s.ok;
    };

    step("服务器信息", false, [&] {
        Json cfg = c.sysConfig();
        Json ver = c.sysVersion();
        std::string name = jStr(cfg, {"server_name"});
        std::string v = jStr(ver, {"version"});
        return (name.empty() ? "服务器" : name) + (v.empty() ? "" : " · 版本 " + v);
    });
    step("账号信息", false, [&] {
        Json u = c.userInfo();
        std::string n = jStr(u, {"username", "name", "nickname"});
        return n.empty() ? "已登录" : "用户 " + n;
    });
    if (!step("媒体库列表", false, [&] {
            x.libs = c.libraries();
            if (x.libs.empty()) throw FnError(FnError::Server, "服务器没有返回任何媒体库");
            std::string names;
            for (auto& l : x.libs) names += (names.empty() ? "" : "、") + l.title;
            return std::to_string(x.libs.size()) + " 个：" + names;
        }))
        x.failedBase = true;
    if (!step("条目列表", true, [&] {
            // first library that has items
            for (auto& l : x.libs) {
                ItemQuery q;
                q.ancestorGuid = l.guid;
                q.pageSize = 20;
                ItemPage p = c.items(q);
                for (auto& m : p.items) {
                    if (x.firstItem.guid.empty()) x.firstItem = m;
                    if (m.type == "TV" && x.series.guid.empty()) x.series = m;
                }
                if (!p.items.empty()) return l.title + "：共 " + std::to_string(p.total) + " 项，取到 " + std::to_string(p.items.size());
            }
            throw FnError(FnError::Server, "所有媒体库都是空的");
        }))
        x.failedBase = true;
    // keep looking for a series in the other libraries
    if (!x.failedBase && x.series.guid.empty())
        for (auto& l : x.libs) {
            if (l.category != "TV") continue;
            try {
                ItemQuery q;
                q.ancestorGuid = l.guid;
                q.pageSize = 5;
                for (auto& m : c.items(q).items)
                    if (m.type == "TV") { x.series = m; break; }
            } catch (const FnError&) {}
        }
    step("条目详情", true, [&] {
        MediaItem d = c.itemDetail(x.firstItem.guid);
        return d.title + "（" + (d.type.empty() ? "?" : d.type) + "）";
    });
    step("剧集季与集", true, [&] {
        if (x.series.guid.empty()) return std::string("跳过：没有剧集");
        auto seasons = c.seasons(x.series.guid);
        if (seasons.empty()) throw FnError(FnError::Server, x.series.title + " 没有季");
        x.episodes = c.episodes(seasons[0].guid);
        return x.series.title + "：" + std::to_string(seasons.size()) + " 季，" + seasons[0].title + " 有 " +
               std::to_string(x.episodes.size()) + " 集";
    });
    if (!step("播放信息", true, [&] {
            x.playItemGuid = !x.episodes.empty() ? x.episodes[0].guid : x.firstItem.guid;
            if (x.firstItem.type == "TV" && x.episodes.empty()) throw FnError(FnError::Server, "没有可播放的集");
            x.pi = c.playInfo(x.playItemGuid);
            if (x.pi.mediaGuid.empty()) throw FnError(FnError::Server, "play/info 没有返回 media_guid");
            return "media_guid " + x.pi.mediaGuid.substr(0, 8) + "…，续播位置 " + std::to_string(x.pi.ts) + " 秒";
        }))
        x.failedBase = true;
    bool haveStream = step("媒体流", true, [&] {
        x.si = c.stream(x.pi.mediaGuid);
        return x.si.videoCodec + " " + std::to_string(x.si.width) + "x" + std::to_string(x.si.height) + "，音轨 " +
               std::to_string(x.si.audio.size()) + "，字幕 " + std::to_string(x.si.subtitles.size()) + "，画质 " +
               std::to_string(x.si.qualities.size());
    });
    step("转码（play/play）", haveStream || true, [&] {
        if (!haveStream) return std::string("跳过：没有媒体流信息");
        if (x.si.qualities.empty()) return std::string("跳过：服务器没有转码画质");
        const Quality* q = &x.si.qualities.back();  // lowest quality = cheapest transcode
        std::string audio = x.si.audio.empty() ? x.pi.audioGuid : x.si.audio[0].guid;
        std::string url = c.transcodeUrl(x.si, *q, audio, "", 0);
        HttpResponse r = c.fetch(url, 4096);
        if (!r.transportOk()) throw FnError(FnError::Network, "网络错误：" + r.error);
        if (r.status != 200) throw FnError(FnError::Server, "播放列表 HTTP " + std::to_string(r.status));
        if (r.body.rfind("#EXTM3U", 0) != 0) throw FnError(FnError::Version, "转码地址返回的不是 HLS 播放列表");
        return q->label() + " → 已取得 HLS 播放列表";
    });
    step("原画读取（1MB Range）", true, [&] {
        if (!haveStream && x.pi.mediaGuid.empty()) return std::string("跳过：没有 media_guid");
        PlaySource src = c.playSource(x.pi.mediaGuid);
        HttpRequest r;
        r.url = src.url;
        r.headers = src.headers;
        r.headers.push_back({"Range", "bytes=0-1048575"});
        r.maxBytes = 2u << 20;
        r.timeoutSec = 30;
        HttpResponse resp = httpPerform(r);
        if (!resp.transportOk()) throw FnError(FnError::Network, "网络错误：" + resp.error);
        if (resp.status != 200 && resp.status != 206)
            throw FnError(FnError::Server, "HTTP " + std::to_string(resp.status) + "（需要 200 或 206）");
        if (resp.body.size() < 1024) throw FnError(FnError::Server, "只读到 " + std::to_string(resp.body.size()) + " 字节");
        return "HTTP " + std::to_string(resp.status) + "，读到 " + std::to_string(resp.body.size() / 1024) + " KB" +
               (resp.status == 206 ? "，支持 Range" : "，服务器不支持 Range（拖动进度会慢）");
    });
    step("图片", true, [&] {
        std::string path = !x.firstItem.poster.empty() ? x.firstItem.poster : x.firstItem.still;
        if (path.empty()) return std::string("跳过：第一个条目没有图片");
        HttpResponse r = c.fetch(c.imageUrl(path, 300));
        if (!r.transportOk()) throw FnError(FnError::Network, "网络错误：" + r.error);
        if (r.status != 200) throw FnError(FnError::Server, "HTTP " + std::to_string(r.status));
        ImageFormat f = sniffImage(r.body);
        if (f == ImageFormat::Unknown) throw FnError(FnError::Parse, "无法识别的图片格式（" + std::to_string(r.body.size()) + " 字节）");
        if (f == ImageFormat::Webp) {
            int w, h;
            std::vector<uint8_t> px;
            if (!decodeWebp(r.body, w, h, px)) throw FnError(FnError::Parse, "webp 解码失败");
            return "webp " + std::to_string(w) + "x" + std::to_string(h) + "，解码成功";
        }
        return std::string(f == ImageFormat::Jpeg ? "jpg" : f == ImageFormat::Png ? "png" : "gif") + "，" +
               std::to_string(r.body.size() / 1024) + " KB";
    });
    log::info("diagnostics: " + diagSummary(out));
    return out;
}

std::string diagSummary(const std::vector<DiagStep>& steps) {
    int ok = 0, fail = 0, skip = 0;
    for (auto& s : steps) (s.ok ? ok : s.skipped ? skip : fail)++;
    std::string r = std::to_string(ok) + " 项通过，" + std::to_string(fail) + " 项失败";
    if (skip) r += "，" + std::to_string(skip) + " 项跳过";
    return r;
}

}  // namespace fn
