// Player screen: mpv VideoView + right-hand setting panel (画质 / 音轨 / 字幕 / 倍速 / 比例) and episode panel.
// Panel look after wiliwili's player_setting.xml; playback logic follows FnApi.kt / FlyNarwhal (see README).
#include <algorithm>

#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/ui.hpp"
#include "app/video_view.hpp"
#include "core/config.hpp"

using namespace brls;

namespace app {

namespace {

// ---------------------------------------------------------------------------------- side panel
class SidePanel : public Box {
public:
    struct Row {
        std::string text, detail;
        bool selected = false;
        std::function<void()> action;
    };

    SidePanel() : Box(Axis::COLUMN) {
        setPositionType(PositionType::ABSOLUTE);
        setPositionTop(0);
        setPositionRight(0);
        setWidth(470);
        setHeightPercentage(100);
        setBackgroundColor(nvgRGBA(18, 20, 25, 236));
        setVisibility(Visibility::GONE);
        registerAction("返回", BUTTON_B, [this](View*) {
            back();
            return true;
        });
    }

    void open(const std::string& title, std::vector<Row> rows) {
        stack.push_back({title, std::move(rows)});
        render();
    }
    void replaceTop(std::vector<Row> rows) {
        if (stack.empty()) return;
        stack.back().rows = std::move(rows);
        render();
    }
    void back() {
        if (!stack.empty()) stack.pop_back();
        if (stack.empty()) close();
        else render();
    }
    void close() {
        stack.clear();
        setVisibility(Visibility::GONE);
        open_ = false;
        ui::moveFocusOutOf(this, nullptr);
        clearViews();
        if (onClosed) onClosed();
    }
    bool isOpen() const { return open_; }

    std::function<void()> onClosed;

private:
    struct Level {
        std::string title;
        std::vector<Row> rows;
    };

    void render() {
        ui::moveFocusOutOf(this, nullptr);
        clearViews();
        setVisibility(Visibility::VISIBLE);
        open_ = true;
        Level lv = stack.back();  // copy: actions may modify the stack while we iterate
        auto* head = new Box(Axis::ROW);
        head->setPadding(22, 28, 12, 28);
        head->setAlignItems(AlignItems::CENTER);
        auto* bar = new Box();
        bar->setWidth(5);
        bar->setHeight(24);
        bar->setCornerRadius(2);
        bar->setBackgroundColor(ui::accent());
        bar->setMarginRight(12);
        head->addView(bar);
        head->addView(ui::label(lv.title, 26));
        addView(head);

        auto* sc = new ScrollingFrame();
        sc->setGrow(1.0f);
        auto* col = new Box(Axis::COLUMN);
        col->setPadding(4, 14, 24, 14);
        sc->setContentView(col);
        View* focus = nullptr;
        for (auto& r : lv.rows) {
            auto* row = new Box(Axis::ROW);
            row->setFocusable(true);
            row->setHeight(54);
            row->setPadding(0, 16, 0, 16);
            row->setMargins(2, 0, 2, 0);
            row->setCornerRadius(8);
            row->setAlignItems(AlignItems::CENTER);
            auto* t = ui::label(r.text, 21, r.selected ? ui::accent() : nvgRGB(255, 255, 255));
            t->setGrow(1.0f);
            t->setSingleLine(true);
            row->addView(t);
            std::string right = r.selected && r.detail.empty() ? "✓" : r.detail;
            if (!right.empty()) {
                auto* d = ui::label(right, 18, r.selected ? ui::accent() : ui::textDim());
                d->setMarginLeft(10);
                row->addView(d);
            }
            auto act = r.action;
            // Next frame: the action usually re-renders the panel, which deletes this row.
            row->registerClickAction([act](View*) {
                if (act) brls::sync(act);
                return true;
            });
            col->addView(row);
            if (!focus || r.selected) focus = row;
        }
        addView(sc);
        if (focus) Application::giveFocus(focus);
    }

    std::vector<Level> stack;
    bool open_ = false;
};

// ---------------------------------------------------------------------------------- bottom bar views
// Custom-drawn view helper.
class DrawView : public View {
public:
    std::function<void(NVGcontext*, float, float, float, float)> fn;
    void draw(NVGcontext* vg, float x, float y, float w, float h, Style, FrameContext*) override {
        if (fn) fn(vg, x, y, w, h);
    }
};

// wiliwili-style progress slider: focusable, <- / -> seek with the HUD, A pauses.
class SeekBar : public View {
public:
    explicit SeekBar(VideoView* v) : video(v) {
        setFocusable(true);
        setHeight(36);
        setHideHighlight(true);
    }
    void draw(NVGcontext* vg, float x, float y, float w, float h, Style, FrameContext*) override {
        bool f = isFocused();
        float cy = y + h / 2, th = f ? 8.0f : 5.0f;
        double dur = video->duration(), pos = video->shownPosition();
        float frac = dur > 0 ? (float)std::min(1.0, std::max(0.0, pos / dur)) : 0;
        float cache = dur > 0 ? (float)std::min(1.0, video->cachedEnd() / dur) : 0;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, cy - th / 2, w, th, th / 2);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 60));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, cy - th / 2, w * cache, th, th / 2);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 100));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, cy - th / 2, w * frac, th, th / 2);
        nvgFillColor(vg, ui::accent());
        nvgFill(vg);
        if (f) {  // glow ring around the knob when focused
            nvgBeginPath(vg);
            nvgCircle(vg, x + w * frac, cy, 17);
            nvgFillColor(vg, nvgRGBA(0x2F, 0x7B, 0xFF, 90));
            nvgFill(vg);
        }
        nvgBeginPath(vg);
        nvgCircle(vg, x + w * frac, cy, f ? 11 : 8);
        nvgFillColor(vg, nvgRGB(255, 255, 255));
        nvgFill(vg);
    }
    VideoView* video;
};

Box* barButton(const std::string& text, std::function<void()> onClick, Label** labelOut = nullptr) {
    auto* b = new Box(Axis::ROW);
    b->setFocusable(true);
    b->setPadding(8, 18, 8, 18);
    b->setMarginLeft(10);
    b->setCornerRadius(8);
    b->setBackgroundColor(nvgRGBA(255, 255, 255, 36));
    b->setHideHighlightBackground(true);
    auto* l = ui::label(text, 19);
    b->addView(l);
    if (labelOut) *labelOut = l;
    b->registerClickAction([onClick](View*) {
        onClick();
        return true;
    });
    return b;
}

// ---------------------------------------------------------------------------------- activity
struct Loaded {
    fn::PlayInfo pi;
    fn::StreamInfo si;
    fn::PlaySource src;
    int qualityIdx = 0;  // 0 = 原画 (direct, media/range); k = si.qualities[k-1] via play/play HLS
    std::vector<fn::MediaItem> playlist;
    int index = -1;
    std::string audioGuid, subGuid;
    double start = 0;
};

class PlayerActivity : public Activity {
public:
    explicit PlayerActivity(PlayRequest req) : req(std::move(req)) {}
    ~PlayerActivity() override { alive->store(false); }

    View* createContentView() override {
        auto* root = new Box(Axis::COLUMN);
        root->setBackgroundColor(nvgRGB(0, 0, 0));
        video = new VideoView();
        video->setDimensions(View::AUTO, View::AUTO);
        root->addView(video);
        buildBar(root);
        panel = new SidePanel();
        panel->onClosed = [this] {
            video->setInfoVisible(true);
            Application::giveFocus(returnFocus ? returnFocus : video);
            returnFocus = nullptr;
        };
        root->addView(panel);
        return root;
    }

    void onContentAvailable() override {
        VideoView* v = video;
        v->registerAction("暂停/播放", BUTTON_A, [v](View*) { v->togglePause(); return true; });
        v->registerAction("返回", BUTTON_B, [this](View*) { close(); return true; }, false, false, SOUND_BACK);
        v->registerAction("快退", BUTTON_NAV_LEFT, [v](View*) { v->seekRelative(-10); return true; }, true, true);
        v->registerAction("快进", BUTTON_NAV_RIGHT, [v](View*) { v->seekRelative(10); return true; }, true, true);
        v->registerAction("后退 60 秒", BUTTON_LB, [v](View*) { v->seekRelative(-60); return true; }, true, true);
        v->registerAction("前进 60 秒", BUTTON_RB, [v](View*) { v->seekRelative(60); return true; }, true, true);
        v->registerAction("减速", BUTTON_LT, [v](View*) { stepSpeed(v, -1); return true; }, true);
        v->registerAction("加速", BUTTON_RT, [v](View*) { stepSpeed(v, 1); return true; }, true);
        v->registerAction("音量+", BUTTON_NAV_UP, [v](View*) { v->changeVolume(10); return true; }, true, true);
        // ↓ : with the OSD showing it moves into the bottom bar, otherwise it lowers the volume
        v->registerAction("控制条", BUTTON_NAV_DOWN, [this, v](View*) {
            if (v->osdActive()) Application::giveFocus(seek);
            else v->changeVolume(-10);
            return true;
        }, true, true);
        v->registerAction("设置", BUTTON_X, [this](View*) { fromVideo(); openSettings(); return true; }, true);
        v->registerAction("选集", BUTTON_Y, [this](View*) { fromVideo(); openEpisodes(); return true; }, true);
        v->registerAction("下一集", BUTTON_START, [this](View*) { step(1); return true; }, true);
        v->registerAction("上一集", BUTTON_BACK, [this](View*) { step(-1); return true; }, true);
#if !defined(__SWITCH__) && !defined(__PSV__)
        v->registerAction(BrlsKeyCombination(BRLS_KBD_KEY_SPACE), [v](View*) { v->togglePause(); return true; });
#endif
        v->onEnded = [this] { onEnded(); };
        v->onError = [this](const std::string& m) {
            Logger::error("player: {}", m);
            video->setStatus(m + "（B 返回，X 切换画质）");
        };
        v->onLoaded = [this] { onLoaded(); };
        timer.setPeriod(15000);
        timer.setCallback([this] { report(); });
        timer.start();
        barTimer.setPeriod(100);
        barTimer.setCallback([this] { updateBar(); });
        barTimer.start();
        Application::giveFocus(v);
        start(req.itemGuid, req.startSec, -1);
    }

    void willDisappear(bool reset) override {
        Activity::willDisappear(reset);
    }

private:
    static void stepSpeed(VideoView* v, int dir) {
        int cur = 2;
        for (int i = 0; i < VideoView::kSpeedCount; i++)
            if (std::abs(VideoView::kSpeeds[i] - v->speed()) < 0.01) cur = i;
        v->setSpeed(VideoView::kSpeeds[std::max(0, std::min(VideoView::kSpeedCount - 1, cur + dir))]);
    }

    // ------------------------------------------------------------------ bottom bar
    void buildBar(Box* root) {
        bar = new Box(Axis::COLUMN);
        bar->setPositionType(PositionType::ABSOLUTE);
        bar->setPositionBottom(0);
        bar->setPositionLeft(0);
        bar->setWidthPercentage(100);
        bar->setHeight(150);
        bar->setJustifyContent(JustifyContent::FLEX_END);
        bar->setVisibility(Visibility::INVISIBLE);

        auto* grad = new DrawView();
        grad->setPositionType(PositionType::ABSOLUTE);
        grad->setPositionTop(0);
        grad->setPositionLeft(0);
        grad->setWidthPercentage(100);
        grad->setHeightPercentage(100);
        grad->fn = [](NVGcontext* vg, float x, float y, float w, float h) {
            nvgBeginPath(vg);
            nvgRect(vg, x, y, w, h);
            nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + h, nvgRGBA(0, 0, 0, 0), nvgRGBA(0, 0, 0, 225)));
            nvgFill(vg);
        };
        bar->addView(grad);

        seek = new SeekBar(video);
        seek->setMargins(0, 40, 0, 40);
        seek->registerAction("快退", BUTTON_NAV_LEFT, [this](View*) { video->seekRelative(-10); return true; }, true, true);
        seek->registerAction("快进", BUTTON_NAV_RIGHT, [this](View*) { video->seekRelative(10); return true; }, true, true);
        seek->registerAction("暂停/播放", BUTTON_A, [this](View*) { video->togglePause(); return true; }, true);
        seek->registerAction("返回画面", BUTTON_NAV_UP, [this](View*) { Application::giveFocus(video); return true; }, true);
        bar->addView(seek);

        auto* row = new Box(Axis::ROW);
        row->setAlignItems(AlignItems::CENTER);
        row->setPadding(2, 40, 16, 40);
        playBtn = barButton("暂停", [this] { video->togglePause(); }, &playLabel);
        playBtn->setMarginLeft(0);
        playBtn->setWidth(84);
        playLabel->setWidth(48);
        row->addView(playBtn);
        auto* time = new DrawView();
        time->setWidth(210);
        time->setHeight(40);
        time->setMarginLeft(16);
        time->fn = [this](NVGcontext* vg, float x, float y, float w, float h) {
            nvgFontFaceId(vg, Application::getDefaultFont());
            nvgFontSize(vg, 22);
            nvgFillColor(vg, nvgRGB(235, 235, 235));
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            std::string t = ui::fmtTime((int)video->shownPosition()) + " / " + ui::fmtTime((int)video->duration());
            nvgText(vg, x, y + h / 2, t.c_str(), nullptr);
        };
        row->addView(time);
        auto* spacer = new Box();
        spacer->setGrow(1.0f);
        row->addView(spacer);
        row->addView(barButton("选集", [this] { fromBar(); openEpisodes(); }));
        row->addView(barButton("画质", [this] { fromBar(); openQuality(); }));
        row->addView(barButton("字幕", [this] { fromBar(); openSubtitles(); }));
        row->addView(barButton("音轨", [this] { fromBar(); openAudio(); }));
        row->addView(barButton("倍速", [this] { fromBar(); openSpeed(); }, &speedLabel));
        row->addView(barButton("设置", [this] { fromBar(); openSettings(); }));
        bar->addView(row);
        bar->registerAction("返回画面", BUTTON_B, [this](View*) { Application::giveFocus(video); return true; });
        root->addView(bar);
    }

    bool focusInBar() {
        for (View* p = Application::getCurrentFocus(); p; p = p->getParent())
            if (p == bar) return true;
        return false;
    }
    void fromBar() {
        returnFocus = Application::getCurrentFocus();
        video->setInfoVisible(false);
    }
    void fromVideo() {
        returnFocus = video;
        video->setInfoVisible(false);
    }

    void updateBar() {
        if (!video) return;
        bool pinned = focusInBar() || panel->isOpen();
        video->setOsdPinned(pinned);
        bool vis = video->osdActive() && !panel->isOpen();
        bar->setVisibility(vis ? Visibility::VISIBLE : Visibility::INVISIBLE);
        video->setSubtitleLift(vis);
        playLabel->setText(video->paused() ? "播放" : "暂停");
        char sp[16];
        snprintf(sp, sizeof sp, "倍速 %.2gx", video->speed());
        speedLabel->setText(std::abs(video->speed() - 1.0) < 0.01 ? "倍速" : sp);
        checkSlowNetwork();
    }

    // Bits per second the current stream needs (0 if unknown).
    double currentBitrate() const {
        if (hls) return cur.si.qualities[cur.qualityIdx - 1].bitrate;
        if (cur.si.bps > 0) return cur.si.bps;
        double d = video->duration();
        return d > 0 && cur.si.size > 0 ? cur.si.size * 8.0 / d : 0;
    }

    // Playback keeps stalling: offer the best transcode quality the measured link speed can carry.
    void checkSlowNetwork() {
        if (slowHinted || closing || !video->isLoaded() || panel->isOpen()) return;
        if (video->stallCount() < 2 && video->bufferingSecs() < 10) return;
        double speed = video->netSpeedAvgBps();
        if (speed <= 0) return;
        slowHinted = true;
        double need = currentBitrate();
        int best = -1, lowest = -1;
        for (size_t i = 0; i < cur.si.qualities.size(); i++) {
            const auto& q = cur.si.qualities[i];
            if (q.bitrate <= 0 || (int)i + 1 == cur.qualityIdx) continue;
            if (need > 0 && q.bitrate >= need) continue;
            if (lowest < 0 || q.bitrate < cur.si.qualities[lowest].bitrate) lowest = (int)i;
            if (q.bitrate <= speed * 0.8 && (best < 0 || q.bitrate > cur.si.qualities[best].bitrate)) best = (int)i;
        }
        if (best < 0) best = lowest;
        char sp[32];
        snprintf(sp, sizeof sp, "%.1f Mbps", speed / 1e6);
        Logger::info("player: slow network, avg {} need {:.1f} Mbps, stalls {}, suggest {}", sp, need / 1e6,
                     video->stallCount(), best < 0 ? "none" : cur.si.qualities[best].label());
        if (best < 0) {
            video->showOsd(std::string("网络较慢（约 ") + sp + "），已经是最低画质");
            return;
        }
        const fn::Quality q = cur.si.qualities[best];
        std::string curLabel = hls ? cur.si.qualities[cur.qualityIdx - 1].label() : "原画";
        std::string msg = std::string("一直在缓冲：实测网速约 ") + sp;
        if (need > 0) {
            char nb[32];
            snprintf(nb, sizeof nb, "%.1f Mbps", need / 1e6);
            msg += std::string("，当前「") + curLabel + "」需要约 " + nb;
        }
        msg += "。\n\n切换到「" + q.label() + "」（服务器转码）？";
        int idx = best + 1;
        auto* d = new Dialog(msg);
        d->addButton("切换", [this, idx] { reloadAt(idx, cur.audioGuid, cur.subGuid.empty() ? "-" : cur.subGuid); });
        d->addButton("切换并设为默认", [this, idx, res = q.resolution] {
            fn::Config::instance().update([res](fn::Settings& st) { st.quality = res; });
            reloadAt(idx, cur.audioGuid, cur.subGuid.empty() ? "-" : cur.subGuid);
        });
        d->addButton("不用", [] {});
        d->open();
    }

    // ------------------------------------------------------------------ loading
    void start(const std::string& guid, int startSec, int qualityOverride, const std::string& audioGuid = "",
               const std::string& subGuid = "", bool keepList = false) {
        int myEpoch = ++epoch;
        slowHinted = false;
        video->setStatus("");
        video->setTitle(cur.pi.item.title.empty() ? "" : displayTitle(cur.pi.item));
        fn::Settings cfg = fn::Config::instance().get();
        auto oldList = keepList ? cur.playlist : std::vector<fn::MediaItem>();
        int oldIndex = keepList ? cur.index : -1;
        auto reqList = req.playlist;
        int reqIndex = req.index;
        std::string wantQuality = cfg.quality;
        fn::async<Loaded>(
            [=]() {
                Loaded L;
                auto& c = client();
                L.pi = c.playInfo(guid);
                L.si = c.stream(L.pi.mediaGuid);
                if (L.si.audio.empty() && L.si.videoGuid.empty()) throw fn::FnError(fn::FnError::Server, "服务器没有返回可播放的媒体流");
                L.audioGuid = audioGuid.empty() ? L.pi.audioGuid : audioGuid;
                L.subGuid = subGuid == "-" ? "" : (subGuid.empty() ? L.pi.subtitleGuid : subGuid);
                // quality: explicit pick > default from settings (原画 or a resolution label)
                L.qualityIdx = 0;
                if (qualityOverride >= 0) {
                    L.qualityIdx = qualityOverride;
                } else if (wantQuality != "原画") {
                    for (size_t i = 0; i < L.si.qualities.size(); i++)
                        if (L.si.qualities[i].resolution == wantQuality) { L.qualityIdx = (int)i + 1; break; }
                }
                L.start = startSec >= 0 ? startSec : L.pi.ts;
                int dur = L.pi.item.duration;
                if (dur > 0 && L.start >= dur - 30) L.start = 0;
                if (L.qualityIdx > 0 && L.qualityIdx <= (int)L.si.qualities.size()) {
                    L.src = c.playSource(L.pi.mediaGuid);
                    L.src.url = c.transcodeUrl(L.si, L.si.qualities[L.qualityIdx - 1], L.audioGuid, L.subGuid, 0);
                } else {
                    L.qualityIdx = 0;
                    L.src = c.playSource(L.pi.mediaGuid);
                }
                // playlist: the season's episodes
                if (keepList) {
                    L.playlist = oldList;
                    L.index = oldIndex;
                } else if (!reqList.empty()) {
                    L.playlist = reqList;
                    L.index = reqIndex;
                } else if (L.pi.item.type == "Episode" && !L.pi.parentGuid.empty()) {
                    try { L.playlist = c.episodes(L.pi.parentGuid); } catch (const fn::FnError&) {}
                }
                L.index = -1;
                for (size_t i = 0; i < L.playlist.size(); i++)
                    if (L.playlist[i].guid == L.pi.itemGuid) L.index = (int)i;
                return L;
            },
            [this, myEpoch](fn::Result<Loaded> r) {
                if (myEpoch != epoch) return;
                if (!r.ok) {
                    video->setStatus(r.error + "（B 返回）");
                    return;
                }
                cur = r.value;
                req.playlist = cur.playlist;
                req.index = cur.index;
                req.itemGuid = cur.pi.itemGuid;
                video->setTitle(displayTitle(cur.pi.item));
                hls = cur.qualityIdx > 0;
                std::string q = hls ? cur.si.qualities[cur.qualityIdx - 1].label() : "原画";
                video->setInfo(q + " · " + std::to_string(cur.si.width) + "x" + std::to_string(cur.si.height));
                VideoLoad vl;
                vl.url = cur.src.url;
                vl.headers = cur.src.headers;
                vl.userAgent = cur.src.userAgent;
                vl.start = cur.start;
                vl.hwdec = fn::Config::instance().get().hwdec;
                lastReport = 0;
                video->load(vl);
                if (getenv("FNTVNX_TRACE")) {
                    Logger::info("player: loading {} guid={} start={} hls={}", vl.url, cur.pi.itemGuid, cur.start, hls);
                }
            },
            alive);
    }

    static std::string displayTitle(const fn::MediaItem& m) {
        if (m.type == "Episode") {
            std::string t = m.tvTitle.empty() ? m.parentTitle : m.tvTitle;
            t += " S" + std::to_string(m.seasonNumber) + "E" + std::to_string(m.episodeNumber);
            if (!m.title.empty()) t += " " + m.title;
            return t;
        }
        return m.title;
    }

    void onLoaded() {
        if (hls) return;  // transcoded stream has one audio track baked in (re-requested on change)
        // external subtitle files from the API
        for (auto& s : cur.si.subtitles)
            if (s.external) video->addSubtitle(client().subtitleUrl(s.guid), s.title.empty() ? "外挂字幕" : s.title, s.language);
        // restore the server-side track choice
        int a = 0;
        for (size_t i = 0; i < cur.si.audio.size(); i++)
            if (cur.si.audio[i].guid == cur.audioGuid) a = (int)i;
        auto at = video->tracks("audio");
        if (a > 0 && a < (int)at.size()) video->setAudioTrack(at[a].id, false);
        int sub = -1, internalIdx = 0;
        for (auto& s : cur.si.subtitles) {
            if (s.external) continue;
            if (!cur.subGuid.empty() && s.guid == cur.subGuid) sub = internalIdx;
            internalIdx++;
        }
        auto st = video->tracks("sub");
        if (sub >= 0 && sub < (int)st.size()) video->setSubtitleTrack(st[sub].id, false);
        else video->setSubtitleTrack(0, false);
        if (getenv("FNTVNX_TRACE"))
            Logger::info("player: loaded, {} audio / {} subtitle tracks, hwdec={}", at.size(), video->tracks("sub").size(),
                         video->hwdecCurrent());
    }

    // ------------------------------------------------------------------ progress
    void report(bool final = false, bool completed = false) {
        if (!video || cur.pi.itemGuid.empty() || !video->isLoaded()) return;
        int pos = completed ? (int)video->duration() : (int)video->position();
        int dur = (int)video->duration();
        if (dur <= 0 || pos <= 0) return;
        if (!final && !completed && pos == lastReport) return;
        lastReport = pos;
        if (cur.index >= 0 && cur.index < (int)cur.playlist.size()) {
            auto& e = cur.playlist[cur.index];
            e.ts = pos;
            e.duration = dur;
            if (completed || pos >= dur - 30) e.watched = true;
        }
        fn::PlayInfo pi = cur.pi;
        std::string res = hls ? cur.si.qualities[cur.qualityIdx - 1].resolution : "原画";
        int bitrate = hls ? cur.si.qualities[cur.qualityIdx - 1].bitrate : 0;
        if (getenv("FNTVNX_TRACE")) Logger::info("player: record ts={} duration={}", pos, dur);
        fn::ThreadPool::instance().post([pi, pos, dur, res, bitrate, completed] {
            try {
                client().recordProgress(pi, pos, dur, res, bitrate);
                if (completed) client().markWatched(pi.itemGuid);
            } catch (const std::exception&) {
            }
        });
    }

    void onEnded() {
        report(true, true);
        if (fn::Config::instance().get().autoNext && cur.index >= 0 && cur.index + 1 < (int)cur.playlist.size()) {
            Application::notify("自动播放下一集");
            step(1, false);
        } else {
            close(false);
        }
    }

    void step(int dir, bool reportFirst = true) {
        int ni = cur.index + dir;
        if (cur.index < 0 || ni < 0 || ni >= (int)cur.playlist.size()) {
            video->showOsd(dir > 0 ? "已经是最后一集" : "已经是第一集");
            return;
        }
        if (reportFirst) report(true);
        playEpisode(ni);
    }

    void playEpisode(int i) {
        cur.index = i;
        std::string g = cur.playlist[i].guid;
        req.playlist = cur.playlist;
        req.index = i;
        video->stopPlayback();
        start(g, -1, -1, "", "", true);
    }

    void close(bool saveFirst = true) {
        if (closing) return;
        closing = true;
        if (saveFirst) report(true);
        timer.stop();
        barTimer.stop();
        epoch++;
        video->stopPlayback();
        Application::popActivity(TransitionAnimation::FADE);
    }

    // ------------------------------------------------------------------ panels
    void reloadAt(int quality, const std::string& audio, const std::string& sub) {
        int pos = (int)video->position();
        report(true);
        panel->close();
        video->stopPlayback();
        start(cur.pi.itemGuid, pos, quality, audio, sub, true);
    }

    void openSettings() {
        if (!video->isLoaded() && cur.pi.itemGuid.empty()) return;
        video->showOsd();
        std::string q = hls ? cur.si.qualities[cur.qualityIdx - 1].label() : "原画";
        std::vector<SidePanel::Row> rows;
        rows.push_back({"画质", q, false, [this] { openQuality(); }});
        rows.push_back({"音轨", currentAudioLabel(), false, [this] { openAudio(); }});
        rows.push_back({"字幕", currentSubtitleLabel(), false, [this] { openSubtitles(); }});
        char sp[16];
        snprintf(sp, sizeof sp, "%.2gx", video->speed());
        rows.push_back({"倍速", sp, false, [this] { openSpeed(); }});
        static const char* ar[] = {"自动", "16:9", "4:3", "拉伸填满"};
        rows.push_back({"画面比例", ar[video->aspect()], false, [this] { openAspect(); }});
        panel->open("播放设置", rows);
    }

    std::string currentAudioLabel() {
        if (!hls) {
            for (auto& t : video->tracks("audio"))
                if (t.selected) return t.label();
        } else {
            for (auto& a : cur.si.audio)
                if (a.guid == cur.audioGuid) return a.label();
        }
        return cur.si.audio.empty() ? "-" : cur.si.audio[0].label();
    }

    std::string currentSubtitleLabel() {
        if (!hls) {
            for (auto& t : video->tracks("sub"))
                if (t.selected) return t.label();
        } else {
            for (auto& s : cur.si.subtitles)
                if (s.guid == cur.subGuid) return s.labelSub();
        }
        return "关闭";
    }

    void openQuality() {
        std::vector<SidePanel::Row> rows;
        rows.push_back({"原画", cur.si.width ? std::to_string(cur.si.width) + "x" + std::to_string(cur.si.height) : "", cur.qualityIdx == 0,
                        [this] { if (cur.qualityIdx != 0) reloadAt(0, cur.audioGuid, cur.subGuid.empty() ? "-" : cur.subGuid); else panel->close(); }});
        for (size_t i = 0; i < cur.si.qualities.size(); i++) {
            int idx = (int)i + 1;
            rows.push_back({cur.si.qualities[i].label(), "转码", cur.qualityIdx == idx,
                            [this, idx] { if (cur.qualityIdx != idx) reloadAt(idx, cur.audioGuid, cur.subGuid.empty() ? "-" : cur.subGuid); else panel->close(); }});
        }
        panel->open("画质", rows);
    }

    void openAudio() {
        std::vector<SidePanel::Row> rows;
        if (!hls) {
            for (auto& t : video->tracks("audio")) {
                int id = t.id;
                rows.push_back({t.label(), "", t.selected, [this, id] { video->setAudioTrack(id); panel->close(); }});
            }
        } else {
            for (auto& a : cur.si.audio) {
                std::string g = a.guid;
                rows.push_back({a.label(), "", g == cur.audioGuid,
                                [this, g] { reloadAt(cur.qualityIdx, g, cur.subGuid.empty() ? "-" : cur.subGuid); }});
            }
        }
        if (rows.empty()) rows.push_back({"没有可选音轨", "", false, nullptr});
        panel->open("音轨", rows);
    }

    void openSubtitles() {
        std::vector<SidePanel::Row> rows;
        bool any = false;
        if (!hls) {
            auto subs = video->tracks("sub");
            for (auto& t : subs) any |= t.selected;
            rows.push_back({"关闭", "", !any, [this] { video->setSubtitleTrack(0); panel->close(); }});
            for (auto& t : subs) {
                int id = t.id;
                rows.push_back({t.label(), "", t.selected, [this, id] { video->setSubtitleTrack(id); panel->close(); }});
            }
        } else {
            rows.push_back({"关闭", "", cur.subGuid.empty(), [this] { reloadAt(cur.qualityIdx, cur.audioGuid, "-"); }});
            for (auto& s : cur.si.subtitles) {
                std::string g = s.guid;
                rows.push_back({s.labelSub(), "", g == cur.subGuid, [this, g] { reloadAt(cur.qualityIdx, cur.audioGuid, g); }});
            }
        }
        panel->open("字幕", rows);
    }

    void openSpeed() {
        std::vector<SidePanel::Row> rows;
        for (int i = 0; i < VideoView::kSpeedCount; i++) {
            double s = VideoView::kSpeeds[i];
            char b[16];
            snprintf(b, sizeof b, "%.2gx", s);
            rows.push_back({b, s == 1.0 ? "正常" : "", std::abs(s - video->speed()) < 0.01, [this, s] { video->setSpeed(s); panel->close(); }});
        }
        panel->open("倍速", rows);
    }

    void openAspect() {
        static const char* ar[] = {"自动", "16:9", "4:3", "拉伸填满"};
        std::vector<SidePanel::Row> rows;
        for (int i = 0; i < 4; i++)
            rows.push_back({ar[i], "", video->aspect() == i, [this, i] { video->setAspect(i); panel->close(); }});
        panel->open("画面比例", rows);
    }

    void openEpisodes() {
        if (cur.playlist.size() <= 1) {
            video->showOsd("没有可选的集数");
            return;
        }
        video->showOsd();
        std::vector<SidePanel::Row> rows;
        for (size_t i = 0; i < cur.playlist.size(); i++) {
            auto& e = cur.playlist[i];
            std::string t = "第 " + std::to_string(e.episodeNumber) + " 集";
            if (!e.title.empty() && e.title.find("第") != 0) t += " " + e.title;
            else if (!e.title.empty()) t = e.title;
            std::string d = e.watched ? "✓ 已看" : (e.ts > 0 && e.duration > 0 ? std::to_string(std::min(99, e.ts * 100 / e.duration)) + "%" : "");
            int idx = (int)i;
            bool curEp = (int)i == cur.index;
            rows.push_back({t, curEp ? "正在播放" : d, curEp, [this, idx] {
                                panel->close();
                                if (idx != cur.index) { report(true); playEpisode(idx); }
                            }});
        }
        std::string title = cur.pi.item.seasonNumber > 0 ? "选集 · 第 " + std::to_string(cur.pi.item.seasonNumber) + " 季" : "选集";
        panel->open(title, rows);
    }

    PlayRequest req;
    VideoView* video = nullptr;
    SidePanel* panel = nullptr;
    Box *bar = nullptr, *playBtn = nullptr;
    SeekBar* seek = nullptr;
    Label *playLabel = nullptr, *speedLabel = nullptr;
    View* returnFocus = nullptr;
    RepeatingTimer barTimer;
    Loaded cur;
    bool hls = false, closing = false, slowHinted = false;
    int epoch = 0, lastReport = 0;
    RepeatingTimer timer;
    fn::Alive alive = fn::makeAlive();
};

}  // namespace

void openPlayer(const PlayRequest& req) { Application::pushActivity(new PlayerActivity(req)); }

}  // namespace app
