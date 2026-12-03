#pragma once
// mpv video surface with a NanoVG on-screen display.
// Ported from VidFox's video_view (same author); OSD layout after wiliwili's VideoView.
#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <atomic>
#include <borealis.hpp>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct MpvTrack {
    int id = 0;
    std::string type, lang, title, codec;
    bool selected = false, external = false;
    int channels = 0;
    std::string label() const;  // audio: "中文 · AAC 2.0"; sub: "中文（内封）"
};

struct VideoLoad {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;  // sent with every request (media, playlists, segments)
    std::string userAgent;
    double start = 0;
    bool hwdec = true;
};

class VideoView : public brls::Box {
public:
    VideoView();
    ~VideoView() override;

    void load(const VideoLoad& v);
    void stopPlayback();
    void togglePause();
    void setPaused(bool p);
    void seekRelative(double seconds);
    void seekAbsolute(double seconds);
    void setSpeed(double speed);
    void cycleAspect();
    void setAspect(int mode);  // 0 自动 1 16:9 2 4:3 3 拉伸
    void changeVolume(int delta);
    void showOsd(const std::string& message = "");
    void hideOsd() { osdUntil = 0; }
    bool osdActive() const;
    void setOsdPinned(bool p) { pinned = p; }   // keep the OSD visible (bar focused / panel open)
    void setInfoVisible(bool v) { infoVisible = v; }
    void setSubtitleLift(bool up);              // raise subtitles above the bottom bar
    double cachedEnd() const { return pos + cachedSecs; }
    double shownPosition() const { return seekTarget >= 0 ? seekTarget : pos; }
    // Network: mpv's current read speed and a smoothed average (bits per second), and how often playback
    // has stalled waiting for data since the last load().
    double netSpeedBps() const { return speedNow * 8; }
    double netSpeedAvgBps() const { return speedAvg * 8; }
    int stallCount() const { return stalls; }
    double bufferingSecs() const;  // how long the current stall has lasted (0 if not stalled)

    // tracks ("audio" / "sub")
    std::vector<MpvTrack> tracks(const std::string& type);
    void setAudioTrack(int id, bool toast = true);
    void setSubtitleTrack(int id, bool toast = true);  // 0 = off
    void addSubtitle(const std::string& url, const std::string& title, const std::string& lang);

    double position() const { return pos; }
    double duration() const { return dur; }
    double speed() const { return spd; }
    bool paused() const { return isPaused; }
    bool ended() const { return isEnded; }
    bool isLoaded() const { return loaded; }
    // A player has a file loaded or loading and is not paused or at the end (power: no dimming).
    static bool anyPlaying();
    int aspect() const { return aspectMode; }
    std::string hwdecCurrent();

    void setTitle(const std::string& t) { title = t; }
    void setStatus(const std::string& s) { status = s; }
    void setInfo(const std::string& s) { info = s; }  // e.g. "原画 · 1280x720"
    void setHint(const std::string& s) { hint = s; }

    std::function<void()> onEnded;       // file ended (not a user stop)
    std::function<void()> onLoaded;      // file opened, tracks known
    std::function<void(const std::string&)> onError;

    void draw(NVGcontext* vg, float x, float y, float w, float h, brls::Style style, brls::FrameContext* ctx) override;

    static constexpr double kSpeeds[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0};
    static constexpr int kSpeedCount = 7;

private:
    void initMpv();
    void handleEvents();
    void ensureFbo(int w, int h);
    void drawOsd(NVGcontext* vg, float x, float y, float w, float h);

    mpv_handle* mpv = nullptr;
    mpv_render_context* render = nullptr;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::atomic<bool> redraw{false};

    unsigned int fbo = 0, tex = 0;
    int fboW = 0, fboH = 0;
    int nvgImage = -1;

    double pos = 0, dur = 0, spd = 1.0, cachedSecs = 0, seekTarget = -1;
    double speedNow = 0, speedAvg = 0;  // bytes/s
    int stalls = 0;
    brls::Time stallSince = 0;
    bool isPaused = false, isEnded = false, buffering = true, loaded = false;
    bool started = false;  // load() called and not stopped
    bool oomStopped = false;
    brls::Time lastMemLog = 0;
    static inline std::vector<VideoView*> live;
    int aspectMode = 0;
    bool allocErrorShown = false;
    double volume = 100;
    std::string title, status, osdMessage, info, hint;
    brls::Time osdUntil = 0, seekHudUntil = 0;
    bool pinned = false, infoVisible = true, lifted = false;
};
