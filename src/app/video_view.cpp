// Ported from VidFox (src/app/video_view.cpp), OSD after wiliwili's VideoView.
#include "app/video_view.hpp"

#ifdef __SWITCH__
#include <malloc.h>
#endif

#include <algorithm>

#ifdef __PSV__
// PS Vita: OpenGL ES 2 (PVR_PSP2) through SDL2, as in borealis' sdl_video.cpp.
#include <GLES2/gl2.h>
#include <SDL2/SDL.h>
#define NANOVG_GLES2
#include <nanovg_gl.h>
#define nvglCreateImageFromHandle nvglCreateImageFromHandleGLES2
#else
#include <glad/glad.h>
#define NANOVG_GL3
#include <nanovg_gl.h>
#define nvglCreateImageFromHandle nvglCreateImageFromHandleGL3
#include <GLFW/glfw3.h>
#endif

#ifdef __SWITCH__
#include <switch.h>
#endif

#include <atomic>
#include <clocale>
#include <cmath>

using namespace brls;

namespace {

#ifdef __PSV__
void* getProcAddress(void*, const char* name) { return SDL_GL_GetProcAddress(name); }
#else
void* getProcAddress(void*, const char* name) { return (void*)glfwGetProcAddress(name); }
#endif

std::string fmtSpeed(double v) {
    char buf[16];
    snprintf(buf, sizeof buf, "%.2f", v);
    std::string r = buf;
    while (r.back() == '0') r.pop_back();
    if (r.back() == '.') r.pop_back();
    return r + "x";
}

std::string fmtTime(double s) {
    if (s < 0 || std::isnan(s)) s = 0;
    int t = (int)s;
    char buf[32];
    if (t >= 3600) snprintf(buf, sizeof buf, "%d:%02d:%02d", t / 3600, (t / 60) % 60, t % 60);
    else snprintf(buf, sizeof buf, "%02d:%02d", t / 60, t % 60);
    return buf;
}

constexpr Time kOsdTime = 5000000;  // µs, DESIGN: hide after 5 s of no input

std::string langName(const std::string& l) {
    if (l == "chi" || l == "zho" || l == "zh" || l == "chs" || l == "cht") return "中文";
    if (l == "eng" || l == "en") return "英语";
    if (l == "jpn" || l == "ja") return "日语";
    if (l == "kor" || l == "ko") return "韩语";
    if (l.empty() || l == "und") return "未知";
    return l;
}

}  // namespace

std::string MpvTrack::label() const {
    std::string s = langName(lang);
    if (!title.empty() && title != lang) s += " " + title;
    if (type == "sub") return s + (external ? "（外挂）" : "（内封）");
    std::string tail = codec;
    for (auto& ch : tail) ch = (char)toupper((unsigned char)ch);
    const char* lay = channels == 1 ? "1.0" : channels == 2 ? "2.0" : channels == 6 ? "5.1" : channels == 8 ? "7.1" : "";
    if (*lay) tail += (tail.empty() ? "" : " ") + std::string(lay);
    if (!tail.empty()) s += " · " + tail;
    return s;
}

void heapPoolLog();  // heap_pool.cpp

namespace {
// The malloc heap. libnx claims all process memory as heap at start, so only malloc's figures
// mean anything: "heap grown to" should stay flat while playing (it grows without bound when
// the heap fragments).
void logMemory(const char* why) {
#ifdef __SWITCH__
    struct mallinfo mi = mallinfo();
    u64 total = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    Logger::info("mem[{}]: malloc in use {} MiB, heap grown to {} of {} MiB, free inside {} MiB in {} pieces", why,
                 (size_t)mi.uordblks >> 20, (size_t)mi.arena >> 20, total >> 20, (size_t)mi.fordblks >> 20,
                 (size_t)mi.ordblks);
    heapPoolLog();
#else
    (void)why;
#endif
}
constexpr Time kMemLogPeriod = 60000000;  // µs
}  // namespace

VideoView::VideoView() {
    setFocusable(true);
    setHideHighlight(true);
    setHideClickAnimation(true);
    setGrow(1.0f);
    live.push_back(this);
    initMpv();
}

VideoView::~VideoView() {
    *alive = false;
    live.erase(std::remove(live.begin(), live.end(), this), live.end());
    if (render) {
        mpv_render_context_set_update_callback(render, nullptr, nullptr);
        mpv_render_context_free(render);
    }
    if (mpv) {
        mpv_set_wakeup_callback(mpv, nullptr, nullptr);
        mpv_terminate_destroy(mpv);
    }
    if (nvgImage >= 0) nvgDeleteImage(Application::getNVGContext(), nvgImage);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (tex) glDeleteTextures(1, &tex);
}

void VideoView::initMpv() {
    setlocale(LC_NUMERIC, "C");  // required by libmpv
    mpv = mpv_create();
    if (!mpv) {
        Logger::error("mpv_create failed");
        return;
    }
    // An option this libmpv does not know is rejected without a sound: log it.
    auto opt = [this](const char* name, const char* value) {
        int r = mpv_set_option_string(mpv, name, value);
        if (r < 0) Logger::error("mpv: option {}={} rejected: {}", name, value, mpv_error_string(r));
    };
    opt("terminal", "no");
    opt("msg-level", "all=warn");
    opt("vo", "libmpv");
    opt("keep-open", "yes");  // keep the last frame, report eof via property
    opt("idle", "yes");
    opt("cache", "yes");
    // Slow / far servers: once the cache runs dry, refill several seconds before resuming (also before the
    // first frame) so playback stops rarely for a few seconds instead of stuttering every second.
    opt("cache-pause-wait", "5");
    opt("cache-pause-initial", "yes");
    opt("stream-buffer-size", "1MiB");
#ifdef __SWITCH__
    {
        AppletType at = appletGetAppletType();
        bool full = at == AppletType_Application || at == AppletType_SystemApplication;
        // Title mode has plenty of memory: a deep read-ahead rides out slow patches. Album mode keeps it small.
        opt("demuxer-max-bytes", full ? "200MiB" : "48MiB");
        opt("demuxer-readahead-secs", full ? "300" : "60");
    }
#elif defined(__PSV__)
    // About 330 MiB for everything: keep the read-ahead small.
    opt("demuxer-max-bytes", "24MiB");
    opt("demuxer-readahead-secs", "60");
#else
    opt("demuxer-max-bytes", "200MiB");
    opt("demuxer-readahead-secs", "300");
#endif
    opt("demuxer-max-back-bytes", "16MiB");
    opt("network-timeout", "30");
    opt("audio-pitch-correction", "yes");
    opt("video-timing-offset", "0");
    opt("tls-verify", "no");  // self-signed NAS certificates
    opt("sub-auto", "no");
    opt("sub-font-size", "46");
    opt("demuxer-lavf-o", "protocol_whitelist=[file,http,https,tcp,tls,crypto,data]");
#ifdef __SWITCH__
    // nvtegra-copy is the only hardware path (this libmpv has no nvtegra->GL interop), so every
    // frame is uploaded with glTexSubImage2D. Upload through a reused pixel buffer (mpv 0.39
    // name; "gl-pbo" is rejected). Mesa still makes a staging buffer per upload; heap_pool.cpp
    // keeps those out of the main heap (in VidFox they fragmented it until playback crashed).
    opt("opengl-pbo", "yes");
    opt("vd-lavc-threads", "4");
    opt("vd-lavc-skiploopfilter", "all");
    opt("audio-channels", "stereo");
#elif defined(__PSV__)
    // After wiliwili's PSV settings.
    opt("vd-lavc-threads", "4");
    opt("vd-lavc-skiploopfilter", "all");
    opt("fbo-format", "rgba8");
    opt("video-latency-hacks", "yes");  // otherwise vo_wait_frame() is never woken up
    opt("audio-channels", "stereo");
#endif
    if (mpv_initialize(mpv) < 0) {
        Logger::error("mpv_initialize failed");
        mpv_terminate_destroy(mpv);
        mpv = nullptr;
        return;
    }
    Logger::info("mpv: initialized");
    mpv_request_log_messages(mpv, "warn");
    mpv_opengl_init_params gl{getProcAddress, nullptr};
    int adv = 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, (void*)MPV_RENDER_API_TYPE_OPENGL},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
        {MPV_RENDER_PARAM_ADVANCED_CONTROL, &adv},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    if (mpv_render_context_create(&render, mpv, params) < 0) {
        Logger::error("mpv_render_context_create failed");
        render = nullptr;
    } else {
        // A new video frame (from mpv's thread): wake the idle main loop to draw it.
        mpv_render_context_set_update_callback(
            render,
            [](void* p) {
                static_cast<VideoView*>(p)->redraw = true;
                Application::requestFrame();
            },
            this);
    }

    mpv_observe_property(mpv, 1, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 2, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 3, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 4, "speed", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 5, "paused-for-cache", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 6, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 7, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv, 8, "seeking", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv, 9, "cache-speed", MPV_FORMAT_INT64);

    mpv_set_wakeup_callback(
        mpv,
        [](void* p) {
            auto* self = static_cast<VideoView*>(p);
            std::weak_ptr<bool> w = self->alive;
            brls::sync([self, w] {
                auto a = w.lock();
                if (a && *a) self->handleEvents();
            });
        },
        this);
}

void VideoView::load(const VideoLoad& v) {
    if (!mpv) {
        if (onError) onError("mpv 初始化失败");
        return;
    }
    Logger::info("mpv: load {} (start {:.0f}s)", v.url, v.start);
    started = true;
    isEnded = false;
    buffering = true;
    loaded = false;
    speedNow = speedAvg = 0;
    stalls = 0;
    stallSince = getCPUTimeUsec();
    pos = 0;
    dur = 0;
    status.clear();
    mpv_set_property_string(mpv, "hwdec", v.hwdec ? (
#ifdef __SWITCH__
        "auto"
#elif defined(__PSV__)
        "vita-copy"  // the Vita's H.264 decoder
#else
        "auto-safe"
#endif
        ) : "no");
    if (!v.userAgent.empty()) mpv_set_property_string(mpv, "user-agent", v.userAgent.c_str());
    // http-header-fields is a comma separated string list: "Name: value,Name2: value2"
    std::string hdr;
    for (auto& h : v.headers) {
        if (h.first == "User-Agent") continue;
        if (!hdr.empty()) hdr += ",";
        hdr += h.first + ": " + h.second;  // no commas in our header values
    }
    mpv_set_property_string(mpv, "http-header-fields", hdr.c_str());
    std::string opts = v.start > 3 ? "start=" + std::to_string((int)v.start) : "";
#ifdef __PSV__
    // The Vita's libmpv is 0.36: loadfile <url> <flags> <options>
    const char* cmd[] = {"loadfile", v.url.c_str(), "replace", opts.c_str(), nullptr};
#else
    // libmpv >= 0.38 (Switch has 0.39): loadfile <url> <flags> <index> <options>
    const char* cmd[] = {"loadfile", v.url.c_str(), "replace", "-1", opts.c_str(), nullptr};
#endif
    if (mpv_command(mpv, cmd) < 0) status = "无法打开视频地址";
    oomStopped = false;
    logMemory("load");
    lastMemLog = getCPUTimeUsec();
    int no = 0;
    mpv_set_property(mpv, "pause", MPV_FORMAT_FLAG, &no);
    showOsd();
}

bool VideoView::anyPlaying() {
    for (auto* v : live)
        if (v->started && !v->isPaused && !v->isEnded) return true;
    return false;
}

void VideoView::stopPlayback() {
    started = false;
    if (!mpv) return;
    const char* cmd[] = {"stop", nullptr};
    mpv_command(mpv, cmd);
}

void VideoView::togglePause() {
    if (!mpv) return;
    const char* cmd[] = {"cycle", "pause", nullptr};
    mpv_command(mpv, cmd);
    showOsd();
}

void VideoView::setPaused(bool p) {
    if (!mpv) return;
    int v = p;
    mpv_set_property(mpv, "pause", MPV_FORMAT_FLAG, &v);
}

void VideoView::seekRelative(double seconds) {
    double base = seekTarget >= 0 ? seekTarget : pos;
    seekAbsolute(base + seconds);
}

void VideoView::seekAbsolute(double target) {
    if (!mpv) return;
    if (target < 0) target = 0;
    if (dur > 0 && target > dur - 1) target = dur - 1;
    seekTarget = target;
    std::string t = std::to_string(target);
    const char* cmd[] = {"seek", t.c_str(), "absolute+keyframes", nullptr};
    mpv_command_async(mpv, 0, cmd);
    seekHudUntil = getCPUTimeUsec() + 1500000;
    showOsd();
}

void VideoView::setSpeed(double s) {
    if (!mpv) return;
    mpv_set_property(mpv, "speed", MPV_FORMAT_DOUBLE, &s);
    showOsd("倍速 " + fmtSpeed(s));
}

void VideoView::setAspect(int mode) {
    if (!mpv) return;
    static const char* names[] = {"自动", "16:9", "4:3", "拉伸填满"};
    aspectMode = ((mode % 4) + 4) % 4;
    const char* ratio[] = {"-1", "16:9", "4:3", "-1"};
    mpv_set_property_string(mpv, "video-aspect-override", ratio[aspectMode]);
    mpv_set_property_string(mpv, "keepaspect", aspectMode == 3 ? "no" : "yes");
    showOsd(std::string("画面比例：") + names[aspectMode]);
}

void VideoView::cycleAspect() { setAspect(aspectMode + 1); }

void VideoView::changeVolume(int delta) {
    if (!mpv) return;
    volume = std::max(0.0, std::min(130.0, volume + delta));
    mpv_set_property(mpv, "volume", MPV_FORMAT_DOUBLE, &volume);
    showOsd("音量 " + std::to_string((int)volume) + "%");
}

void VideoView::showOsd(const std::string& message) {
    osdMessage = message;
    osdUntil = getCPUTimeUsec() + kOsdTime;
}

bool VideoView::osdActive() const {
    return pinned || getCPUTimeUsec() < osdUntil || isPaused || isEnded || !status.empty() || !loaded;
}

void VideoView::setSubtitleLift(bool up) {
    if (!mpv || up == lifted) return;
    lifted = up;
    mpv_set_property_string(mpv, "sub-pos", up ? "80" : "98");
}

double VideoView::bufferingSecs() const {
    if (!buffering || !loaded || !stallSince) return 0;
    return (getCPUTimeUsec() - stallSince) / 1e6;
}

std::string VideoView::hwdecCurrent() {
    if (!mpv) return "";
    char* s = mpv_get_property_string(mpv, "hwdec-current");
    std::string r = s ? s : "";
    if (s) mpv_free(s);
    return r;
}

std::vector<MpvTrack> VideoView::tracks(const std::string& type) {
    std::vector<MpvTrack> out;
    if (!mpv) return out;
    auto str = [&](int i, const char* key) {
        std::string name = "track-list/" + std::to_string(i) + "/" + key;
        char* s = mpv_get_property_string(mpv, name.c_str());
        std::string r = s ? s : "";
        if (s) mpv_free(s);
        return r;
    };
    int64_t n = 0;
    mpv_get_property(mpv, "track-list/count", MPV_FORMAT_INT64, &n);
    for (int i = 0; i < n; i++) {
        if (str(i, "type") != type) continue;
        MpvTrack t;
        t.type = type;
        t.id = atoi(str(i, "id").c_str());
        t.lang = str(i, "lang");
        t.title = str(i, "title");
        t.codec = str(i, "codec");
        t.selected = str(i, "selected") == "yes";
        t.external = str(i, "external") == "yes";
        t.channels = atoi(str(i, "demux-channel-count").c_str());
        out.push_back(t);
    }
    return out;
}

void VideoView::setAudioTrack(int id, bool toast) {
    if (!mpv) return;
    std::string v = std::to_string(id);
    mpv_set_property_string(mpv, "aid", v.c_str());
    if (toast) showOsd("音轨已切换");
}

void VideoView::setSubtitleTrack(int id, bool toast) {
    if (!mpv) return;
    mpv_set_property_string(mpv, "sid", id <= 0 ? "no" : std::to_string(id).c_str());
    if (toast) showOsd(id <= 0 ? "字幕已关闭" : "字幕已切换");
}

void VideoView::addSubtitle(const std::string& url, const std::string& t, const std::string& lang) {
    if (!mpv) return;
    std::string title = t.empty() ? "外挂字幕" : t;
    const char* cmd[] = {"sub-add", url.c_str(), "auto", title.c_str(), lang.c_str(), nullptr};
    mpv_command_async(mpv, 0, cmd);
}

void VideoView::handleEvents() {
    std::string oom;
    while (mpv && oom.empty()) {
        mpv_event* ev = mpv_wait_event(mpv, 0);
        if (ev->event_id == MPV_EVENT_NONE) break;
        switch (ev->event_id) {
            case MPV_EVENT_PROPERTY_CHANGE: {
                auto* p = (mpv_event_property*)ev->data;
                if (p->format == MPV_FORMAT_NONE) break;
                std::string name = p->name;
                if (name == "time-pos") pos = *(double*)p->data;
                else if (name == "duration") dur = *(double*)p->data;
                else if (name == "pause") isPaused = *(int*)p->data;
                else if (name == "speed") spd = *(double*)p->data;
                else if (name == "paused-for-cache") {
                    bool b = *(int*)p->data;
                    if (b && !buffering && loaded) {
                        stalls++;
                        stallSince = getCPUTimeUsec();
                        Logger::info("mpv: stall #{} at {:.0f}s, speed {:.2f} Mbps (avg {:.2f}), cached {:.1f}s", stalls, pos,
                                     speedNow * 8 / 1e6, speedAvg * 8 / 1e6, cachedSecs);
                    } else if (!b && buffering && loaded && stallSince) {
                        Logger::info("mpv: resumed after {:.1f}s", (getCPUTimeUsec() - stallSince) / 1e6);
                    }
                    buffering = b;
                } else if (name == "cache-speed") {
                    speedNow = (double)*(int64_t*)p->data;
                    // Smooth over ~10 samples (mpv reports about once a second); ignore idle zeros once
                    // the cache is full, they say nothing about the link.
                    if (speedNow > 0) speedAvg = speedAvg <= 0 ? speedNow : speedAvg * 0.9 + speedNow * 0.1;
                }
                else if (name == "demuxer-cache-duration") cachedSecs = *(double*)p->data;
                else if (name == "seeking") {
                    if (!*(int*)p->data) seekTarget = -1;
                } else if (name == "eof-reached" && *(int*)p->data && loaded && !isEnded) {
                    isEnded = true;
                    if (onEnded) onEnded();
                }
                break;
            }
            case MPV_EVENT_FILE_LOADED:
                Logger::info("mpv: file loaded in {:.1f}s, hwdec={}, speed {:.2f} Mbps", (getCPUTimeUsec() - stallSince) / 1e6,
                             hwdecCurrent(), speedAvg * 8 / 1e6);
                loaded = true;
                buffering = false;
                if (onLoaded) onLoaded();
                break;
            case MPV_EVENT_PLAYBACK_RESTART:
                buffering = false;
                seekTarget = -1;
                break;
            case MPV_EVENT_END_FILE: {
                auto* e = (mpv_event_end_file*)ev->data;
                Logger::info("mpv: end file, reason {} error {}", (int)e->reason, mpv_error_string(e->error));
                if (e->reason == MPV_END_FILE_REASON_ERROR) {
                    std::string msg = std::string("播放失败：") + mpv_error_string(e->error);
                    status = msg;
                    started = false;
                    if (onError) onError(msg);
                }
                break;
            }
            case MPV_EVENT_LOG_MESSAGE: {
                auto* m = (mpv_event_log_message*)ev->data;
                std::string text = m->text ? m->text : "";
                while (!text.empty() && text.back() == '\n') text.pop_back();
                Logger::info("mpv[{}] {}: {}", m->level ? m->level : "", m->prefix ? m->prefix : "", text);
                // Frame allocation failing means memory is gone; rendering on would crash inside
                // Mesa. Stop after this loop (mpv is still being read here).
                if (text.find("Failed to create buffer") != std::string::npos ||
                    text.find("get_buffer() failed") != std::string::npos)
                    oom = text;
                break;
            }
            default:
                break;
        }
    }
    if (!oom.empty() && !oomStopped) {
        oomStopped = true;
        Logger::error("video: out of memory ({}), stopping playback", oom);
        logMemory("oom");
        stopPlayback();  // mpv frees the decoder and its buffers
        status = "内存不足，已停止播放。按 B 返回后可重新播放";
        if (onError) onError(status);
    }
}

namespace {
// mpv and the FBO setup change GL bindings behind NanoVG's back. NanoVG caches the bound texture,
// so a stale binding makes its font-atlas uploads land in the wrong texture (garbled text).
// Save everything they touch and put it back.
struct GlStateGuard {
    GLint activeTex = 0, tex = 0, program = 0, vao = 0, arrayBuf = 0, unpackBuf = 0, fbo = 0;
    GLint vp[4] = {0, 0, 0, 0};
    GLint unpackAlign = 4, unpackRow = 0, unpackSkipP = 0, unpackSkipR = 0;
    GLboolean blend = GL_FALSE, scissor = GL_FALSE, depth = GL_FALSE, stencil = GL_FALSE, cull = GL_FALSE;
    GlStateGuard() {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuf);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        glGetIntegerv(GL_VIEWPORT, vp);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlign);
#ifndef __PSV__  // GLES 2 has no VAOs, pixel buffers or unpack row settings
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuf);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpackRow);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &unpackSkipP);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &unpackSkipR);
#endif
        blend = glIsEnabled(GL_BLEND);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        depth = glIsEnabled(GL_DEPTH_TEST);
        stencil = glIsEnabled(GL_STENCIL_TEST);
        cull = glIsEnabled(GL_CULL_FACE);
    }
    ~GlStateGuard() {
        auto set = [](GLenum cap, GLboolean on) { on ? glEnable(cap) : glDisable(cap); };
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(vp[0], vp[1], vp[2], vp[3]);
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlign);
#ifndef __PSV__
        glPixelStorei(GL_UNPACK_ROW_LENGTH, unpackRow);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpackSkipP);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, unpackSkipR);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuf);
        glBindVertexArray(vao);
#endif
        glBindBuffer(GL_ARRAY_BUFFER, arrayBuf);
        glUseProgram(program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glActiveTexture(activeTex);
        set(GL_BLEND, blend);
        set(GL_SCISSOR_TEST, scissor);
        set(GL_DEPTH_TEST, depth);
        set(GL_STENCIL_TEST, stencil);
        set(GL_CULL_FACE, cull);
    }
};
}  // namespace

void VideoView::ensureFbo(int w, int h) {
    if (w == fboW && h == fboH && fbo) return;
    // After a failed allocation (out of GPU memory) retry once a second, not every frame.
    static brls::Time lastFail = 0;
    brls::Time now = brls::getCPUTimeUsec();
    if (lastFail && now - lastFail < 1000000) return;
    lastFail = 0;
    GlStateGuard guard;
    NVGcontext* vg = Application::getNVGContext();
    if (nvgImage >= 0) {
        nvgDeleteImage(vg, nvgImage);
        nvgImage = -1;
    }
    // Recreate both objects on every size change. Re-specifying a texture that is still
    // attached to an FBO crashes Mesa on the Switch (st_update_renderbuffer_surface).
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (tex) glDeleteTextures(1, &tex);
    fbo = tex = 0;
    fboW = fboH = 0;

    while (glGetError() != GL_NO_ERROR) {
    }  // drop errors left by earlier GL calls so the check below only sees ours
    // mpv may leave a pixel-unpack buffer bound; glTexImage2D(nullptr) would then read from it.
#ifndef __PSV__
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
#endif
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    #ifdef __PSV__
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#else
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#endif
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (glGetError() != GL_NO_ERROR) {
        Logger::error("video: cannot allocate {}x{} texture", w, h);
        lastFail = now;
        if (onError && !allocErrorShown) {
            allocErrorShown = true;
            onError("显存不足，无法显示视频。请按住 R 键启动任意游戏，进入完整模式再打开 NiuTV。");
        }
        glDeleteTextures(1, &tex);
        tex = 0;
        return;
    }

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
    if (!complete) {
        Logger::error("video: framebuffer {}x{} incomplete", w, h);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        fbo = tex = 0;
        return;
    }
    Logger::info("video: framebuffer {}x{}", w, h);
    fboW = w;
    fboH = h;
    nvgImage = nvglCreateImageFromHandle(vg, tex, w, h, NVG_IMAGE_NODELETE);
    redraw = true;
}

void VideoView::draw(NVGcontext* vg, float x, float y, float w, float h, Style style, FrameContext* ctx) {
    if (started && getCPUTimeUsec() - lastMemLog >= kMemLogPeriod) {
        lastMemLog = getCPUTimeUsec();
        logMemory("playing");
    }
    nvgBeginPath(vg);
    nvgRect(vg, x, y, w, h);
    nvgFillColor(vg, nvgRGB(0, 0, 0));
    nvgFill(vg);

    if (render) {
        float scale = Application::windowScale;
        int pw = (int)(w * scale);
        int ph = (int)(h * scale);
        // Skip frames while the view is still being laid out or animated in (tiny sizes).
        if (pw < 64 || ph < 64) return drawOsd(vg, x, y, w, h);
        ensureFbo(pw, ph);
        if (fbo && redraw.exchange(false) && (mpv_render_context_update(render) & MPV_RENDER_UPDATE_FRAME)) {
            GlStateGuard guard;
            mpv_opengl_fbo f{(int)fbo, pw, ph, 0};
            int flip = 0;
            mpv_render_param rp[] = {
                {MPV_RENDER_PARAM_OPENGL_FBO, &f},
                {MPV_RENDER_PARAM_FLIP_Y, &flip},
                {MPV_RENDER_PARAM_INVALID, nullptr},
            };
            mpv_render_context_render(render, rp);
            mpv_render_context_report_swap(render);
        }
        if (nvgImage >= 0) {
            NVGpaint paint = nvgImagePattern(vg, x, y, w, h, 0, nvgImage, 1.0f);
            nvgBeginPath(vg);
            nvgRect(vg, x, y, w, h);
            nvgFillPaint(vg, paint);
            nvgFill(vg);
        }
    }
    drawOsd(vg, x, y, w, h);
}

namespace {
void pill(NVGcontext* vg, float cx, float cy, const std::string& text, float size, int font) {
    nvgFontFaceId(vg, font);
    nvgFontSize(vg, size);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    float b[4];
    nvgTextBounds(vg, cx, cy, text.c_str(), nullptr, b);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, b[0] - 20, b[1] - 12, b[2] - b[0] + 40, b[3] - b[1] + 24, 10);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 175));
    nvgFill(vg);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgText(vg, cx, cy, text.c_str(), nullptr);
}
}  // namespace

void VideoView::drawOsd(NVGcontext* vg, float x, float y, float w, float h) {
    Time now = getCPUTimeUsec();
    bool osd = osdActive();
    int font = Application::getDefaultFont();

    // Centre: loading / buffering / error.
    std::string centre;
    if (!status.empty()) centre = status;
    else if (!loaded || buffering) {
        centre = loaded ? "缓冲中…" : "正在加载…";
        if (speedNow > 0) {
            char b[48];
            snprintf(b, sizeof b, "  %.1f Mbps", speedNow * 8 / 1e6);
            centre += b;
        }
    }
    if (!centre.empty()) pill(vg, x + w / 2, y + h / 2, centre, 26, font);

    // Seek HUD while seeking.
    if (loaded && seekTarget >= 0 && now < seekHudUntil) {
        std::string t = fmtTime(seekTarget) + " / " + fmtTime(dur);
        pill(vg, x + w / 2, y + h / 2 - 70, t, 34, font);
    }
    // Pause glyph.
    if (loaded && isPaused && centre.empty() && seekTarget < 0) {
        nvgBeginPath(vg);
        nvgCircle(vg, x + w / 2, y + h / 2, 44);
        nvgFillColor(vg, nvgRGBA(0, 0, 0, 150));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + w / 2 - 12, y + h / 2 - 20);
        nvgLineTo(vg, x + w / 2 - 12, y + h / 2 + 20);
        nvgLineTo(vg, x + w / 2 + 22, y + h / 2);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgRGB(255, 255, 255));
        nvgFill(vg);
    }
    if (!osd) return;

    // Top bar: back hint + title + clock-ish info.
    NVGpaint top = nvgLinearGradient(vg, x, y, x, y + 120, nvgRGBA(0, 0, 0, 215), nvgRGBA(0, 0, 0, 0));
    nvgBeginPath(vg);
    nvgRect(vg, x, y, w, 120);
    nvgFillPaint(vg, top);
    nvgFill(vg);
    nvgFontFaceId(vg, font);
    nvgFontSize(vg, 26);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    // "‹" back chevron
    nvgFontSize(vg, 40);
    nvgText(vg, x + 36, y + 14, "\xE2\x80\xB9", nullptr);
    nvgFontSize(vg, 26);
    nvgText(vg, x + 72, y + 24, title.c_str(), nullptr);
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 20);
    nvgFillColor(vg, nvgRGBA(255, 255, 255, 210));
    std::string right = info;
    if (std::abs(spd - 1.0) > 0.01) right += (right.empty() ? "" : "  ·  ") + fmtSpeed(spd);
    if (infoVisible) nvgText(vg, x + w - 36, y + 28, right.c_str(), nullptr);

    // Toast message.
    if (!osdMessage.empty() && now < osdUntil) pill(vg, x + w / 2, y + 96, osdMessage, 22, font);

    // (the bottom bar with the seek slider and buttons is made of real views in PlayerActivity)
}
