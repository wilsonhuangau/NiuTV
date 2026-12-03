// NiuTV: Nintendo Switch client for fnOS 飞牛影视.
#include <borealis.hpp>
#include <cstdlib>
#include <cstring>

#include "app/activities.hpp"
#include "app/exit_guard.hpp"
#include "app/power_log.hpp"
#include "app/screenshot.hpp"
#include "app/session.hpp"
#include "app/version.hpp"
#include "app/video_view.hpp"
#include "core/config.hpp"
#include "core/http.hpp"
#include "core/io_gate.hpp"
#include "core/image_cache.hpp"
#include "core/log.hpp"
#include "core/threads.hpp"
#include "nxzoo/nxzoo.hpp"

#ifdef __SWITCH__
#include <switch.h>
#elif defined(__PSV__)
#include <psp2/kernel/processmgr.h>
extern "C" {
// Extended memory mode (ATTRIBUTE2=12 in CMakeLists): newlib's heap, the default pthread stack and
// the libc heap that the GLES driver allocates from. After wiliwili's PSV build.
unsigned int _newlib_heap_size_user = 220 * 1024 * 1024;
unsigned int _pthread_stack_default_user = 2 * 1024 * 1024;
unsigned int sceLibcHeapSize = 24 * 1024 * 1024;
}
#else
#include <GLFW/glfw3.h>
#endif

namespace {

int tabIndex(const std::string& page) {
    if (page == "home") return 0;
    if (page == "library") return 1;
    if (page == "search") return 2;
    if (page == "mine") return 3;
    if (page == "settings") return 5;  // the separator counts as a sidebar position
    return 0;
}

// --page detail:<guid> / player:<guid>; also detail:first-movie, detail:first-series, player:first-movie,
// player:first-episode (resolved through the API, handy for scripted screenshots).
std::string resolveGuid(const std::string& what) {
    auto& c = app::client();
    if (what.rfind("first-", 0) != 0) return what;
    bool movie = what == "first-movie";
    auto libs = c.libraries();
    for (auto& l : libs) {
        if ((l.category == "Movie") != movie && what != "first-series" && what != "first-episode") continue;
        fn::ItemQuery q;
        q.ancestorGuid = l.guid;
        q.pageSize = 1;
        q.sortColumn = "sort_title";
        q.sortType = "ASC";
        auto items = c.items(q).items;
        if (items.empty()) continue;
        if (what == "first-movie" && items[0].type == "Movie") return items[0].guid;
        if (what == "first-series" && items[0].type == "TV") return items[0].guid;
        if (what == "first-episode" && items[0].type == "TV") {
            auto seasons = c.seasons(items[0].guid);
            if (!seasons.empty()) {
                auto eps = c.episodes(seasons[0].guid);
                if (!eps.empty()) return eps[0].guid;
            }
        }
    }
    return "";
}

void openStartPage() {
    auto& a = app::args();
    const std::string page = a.page;
    if (page == "login" || (!app::hasSavedLogin())) {
        app::showLogin(false);
        return;
    }
    if (page == "diag") {
        app::showMain(0);
        app::openDiagnostics();
        return;
    }
    bool deep = page.rfind("detail:", 0) == 0 || page.rfind("player:", 0) == 0;
    app::showMain(deep ? 0 : tabIndex(page));
    if (!deep) return;
    std::string what = page.substr(page.find(':') + 1);
    bool player = page[0] == 'p';
    fn::async<std::string>([what] { return resolveGuid(what); },
                           [player](fn::Result<std::string> r) {
                               if (!r.ok || r.value.empty()) return brls::Application::notify("找不到页面目标");
                               if (player) {
                                   app::PlayRequest req;
                                   req.itemGuid = r.value;
                                   app::openPlayer(req);
                               } else {
                                   app::openDetailGuid(r.value);
                               }
                           });
}

}  // namespace

int main(int argc, char* argv[]) {
    // Renamed from FnTVNX: move its data folder before anything opens files.
    nxzoo::migrateRenamedApp("NIUTV_HOME", "FnTVNX", "NiuTV", "fntvnx", "niutv");
    bool debug = false;
    auto& a = app::args();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d")) debug = true;
        else if (!strcmp(argv[i], "--server") && i + 1 < argc) a.server = argv[++i];
        else if (!strcmp(argv[i], "--user") && i + 1 < argc) a.user = argv[++i];
        else if (!strcmp(argv[i], "--pass") && i + 1 < argc) a.pass = argv[++i];
        else if (!strcmp(argv[i], "--page") && i + 1 < argc) a.page = argv[++i];
        else if (!strcmp(argv[i], "--query") && i + 1 < argc) a.query = argv[++i];
    }
    if (debug) brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);

#if defined(__SWITCH__) || defined(__PSV__)
    // No console on the Switch: keep a log on the SD card so a crash can be matched to its last step.
    fn::makeDirs(fn::dataDir());
    // Keep the previous run's log for crash reports (the user usually relaunches right away).
    remove(fn::dataPath("log_prev.txt").c_str());
    rename(fn::dataPath("log.txt").c_str(), fn::dataPath("log_prev.txt").c_str());
    if (FILE* lf = fopen(fn::dataPath("log.txt").c_str(), "w")) {
        // One write per line: borealis never flushes on the Switch, so a crash used to lose the last
        // few KB (and a short run all of it), which is exactly the part a crash report needs.
        setvbuf(lf, nullptr, _IOLBF, 4096);
        brls::Logger::setLogOutput(lf);
        brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
    }
#ifdef __SWITCH__
    brls::Logger::info("NiuTV {} start, applet type {}", fn::versionLabel(), (int)appletGetAppletType());
#else
    brls::Logger::info("NiuTV {} start (PS Vita)", fn::versionLabel());
#endif
#endif
    fn::makeDirs(fn::dataDir());
    nxzoo::init({"NiuTV", "牛影", FN_VERSION, fn::versionLabel(), fn::dataDir(), nxzoo::nroPathFromArgs(argc, argv),
                 {"log_prev.txt", "niutv.log"}});

    fn::httpGlobalInit();
    fn::Config::instance().load();
    fn::log::setVerbose(fn::Config::instance().get().verboseLog);
    fn::log::info(std::string("NiuTV ") + fn::versionLabel() + " start");
    app::initSession();
    fn::setMainDispatcher([](std::function<void()> job) { brls::sync(std::move(job)); });
    fn::ImageCache::instance().init(&app::client(), fn::dataPath("cache/images"));
    fn::ThreadPool::instance().post([] { fn::ImageCache::instance().pruneDisk(); });

    brls::Platform::APP_LOCALE_DEFAULT = brls::LOCALE_ZH_HANS;
    if (!brls::Application::init()) {
        brls::Logger::error("Unable to init Borealis application");
        return EXIT_FAILURE;
    }
    brls::Application::createWindow("牛影");
    exitguard::install(fn::dataPath("exit_hang.txt"));
#if !defined(__SWITCH__) && !defined(__PSV__)
    // OS input method off, otherwise a CJK IME swallows the letter keys that stand in for gamepad buttons.
    if (GLFWwindow* w = glfwGetCurrentContext()) glfwSetInputMode(w, GLFW_IME, GLFW_FALSE);
#endif
#if defined(__APPLE__)
    // borealis ships no CJK fallback on macOS (the Switch build uses the bundled font).
    for (const char* path : {"/System/Library/Fonts/STHeiti Medium.ttc", "/System/Library/Fonts/STHeiti Light.ttc",
                             "/System/Library/Fonts/Hiragino Sans GB.ttc"}) {
        if (brls::Application::loadFontFromFile("fn-cjk", path)) {
            NVGcontext* vg = brls::Application::getNVGContext();
            nvgAddFallbackFontId(vg, brls::Application::getFont(brls::FONT_REGULAR), brls::Application::getFont("fn-cjk"));
            break;
        }
    }
#endif
    brls::Application::getPlatform()->setThemeVariant(brls::ThemeVariant::DARK);
    // fnOS blue instead of borealis' teal / wiliwili's pink.
    auto& dark = brls::Theme::getDarkTheme();
    dark.addColor("brls/highlight/color1", nvgRGB(0x2F, 0x7B, 0xFF));
    dark.addColor("brls/highlight/color2", nvgRGB(0x7D, 0xB0, 0xFF));
    dark.addColor("brls/list/listItem_value_color", nvgRGB(0x5C, 0x9A, 0xFF));
    dark.addColor("brls/sidebar/active_item", nvgRGB(0x2F, 0x7B, 0xFF));
    brls::Application::setGlobalQuit(true);
#ifdef __SWITCH__
    // Draw only when something changes (static pages were redrawn at 60 fps).
    brls::Application::setIdleRendering(true);
    // borealis sets NoSuspend (keep running on HOME / sleep), which kept the console half-awake
    // at ~3 W instead of sleeping (seen with VidFox 2026-12-01). Let the system suspend us.
    appletSetFocusHandlingMode(AppletFocusHandlingMode_SuspendHomeSleep);
    // While a video plays the screen must not dim or the console sleep; otherwise as usual.
    static brls::RepeatingTimer wakeTimer;
    wakeTimer.setPeriod(3000);
    wakeTimer.setCallback([] {
        static int held = -1;
        bool want = VideoView::anyPlaying();
        if ((int)want == held) return;
        held = want;
        appletSetMediaPlaybackState(want);
        brls::Logger::info("power: wake state {}", want ? "no dimming/sleep (playing)" : "off");
    });
    wakeTimer.start();
#elif defined(__PSV__)
    brls::Application::setIdleRendering(true);
    // While a video plays, keep resetting the Vita's dim / suspend timers.
    static brls::RepeatingTimer wakeTimer;
    wakeTimer.setPeriod(3000);
    wakeTimer.setCallback([] {
        if (VideoView::anyPlaying()) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
    });
    wakeTimer.start();
#endif
    powerLogStart([] { return std::string(VideoView::anyPlaying() ? "playing" : "menu"); });

    // --server/--user/--pass: log in right away (blocking is fine, this is for desktop testing).
    if (!a.server.empty() && !a.user.empty() && !a.pass.empty() && a.page != "login") {
        try {
            std::string tok = app::client().login(a.server, a.user, a.pass);
            fn::Config::instance().update([&](fn::Settings& s) {
                s.server = app::client().server();
                s.username = a.user;
                s.password = a.pass;
                s.token = tok;
            });
        } catch (const fn::FnError& e) {
            brls::Logger::error("auto login failed: {}", e.what());
        }
    }
    openStartPage();
#ifdef __SWITCH__
    {
        // Album (applet) mode: little memory and only 2 network sessions. Title mode is recommended.
        AppletType at = appletGetAppletType();
        if (at != AppletType_Application && at != AppletType_SystemApplication) {
            fn::log::warn("running in applet mode");
            brls::sync([] {
                auto* d = new brls::Dialog(
                    "当前是相册（小程序）模式：内存很少、只有 2 个网络连接，播放视频可能失败或崩溃。\n\n"
                    "建议退出后按住 R 键启动任意游戏，进入完整模式再打开 NiuTV。");
                d->addButton("知道了", [] {});
                d->open();
            });
        }
    }
#endif
    fn::screenshotInstallFromEnv();
    fn::scriptInstallFromEnv();

    nxzoo::onWindowReady();
    while (brls::Application::mainLoop())
        ;
    exitguard::mark("stopping update / crash report transfers");
    bool nxzooStopped = nxzoo::shutdown(1500);
    exitguard::mark("stopping HTTP");
    bool networkStopped = fn::httpShutdown(2000);
    // Workers whose HTTP call was just refused may still read or write the SD card; stop file
    // access before libnx unmounts it, or they crash inside fread.
    exitguard::mark("stopping file access");
    if (!iogate::shutdown(1000)) brls::Logger::warning("quit: file access still running");
    exitguard::finish(networkStopped && nxzooStopped);
}
