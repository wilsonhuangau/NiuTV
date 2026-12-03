// Command line driver for src/core: login / libs / list / detail / play / selftest.
//   niutv_cli [--server URL] [--user U] [--pass P] <command> [args]
// Defaults: server http://127.0.0.1:5666, account test / test123 (the mock server).
// State (token, saved credentials) lives in $NIUTV_HOME like the app's.
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <set>
#include <thread>

#include "core/config.hpp"
#include "core/crypto.hpp"
#include "core/diag.hpp"
#include "core/log.hpp"
#include "core/fnapi.hpp"
#include "core/image_cache.hpp"
#include "core/image_decode.hpp"

using namespace fn;

static std::string g_server = "http://127.0.0.1:5666", g_user = "test", g_pass = "test123";
static FnClient g_client;

static void connectClient() {
    Config::instance().load();
    Settings s = Config::instance().get();
    g_client.setServer(g_server);
    if (!s.token.empty() && FnClient::normalizeServer(s.server) == FnClient::normalizeServer(g_server)) {
        g_client.setToken(s.token);
        g_client.setCredentials(s.username, s.password);
    }
    g_client.onTokenChanged = [](const std::string& t) {
        Config::instance().update([&](Settings& c) {
            c.server = g_client.server();
            c.username = g_client.username();
            c.token = t;
        });
    };
}

static std::string fmtTime(int s) {
    char b[32];
    snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
    return b;
}

static void printItem(const MediaItem& m) {
    printf("%s  %-4s %s  [%s]%s\n", m.guid.c_str(), m.type.c_str(), m.title.c_str(), m.subtitle().c_str(),
           m.ts > 0 ? ("  ▶ " + fmtTime(m.ts) + "/" + fmtTime(m.duration)).c_str() : "");
}

// ======================================================================= selftest
static int g_fail = 0, g_nok = 0;
#define CHECK(cond, ...)                                                          \
    do {                                                                          \
        if (cond) { g_nok++; printf("  ok   %s\n", #cond); }                      \
        else {                                                                    \
            g_fail++;                                                             \
            printf("  FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond);              \
            printf("" __VA_ARGS__);                                               \
            printf("\n");                                                         \
        }                                                                         \
    } while (0)

static void section(const char* s) { printf("\n== %s\n", s); }

template <class F>
static std::string errOf(F f, FnError::Kind* kind = nullptr) {
    try {
        f();
    } catch (const FnError& e) {
        if (kind) *kind = e.kind;
        return e.what();
    }
    return "";
}

static Json mockGet(const std::string& path) {
    HttpRequest r;
    r.url = g_server + path;
    HttpResponse resp = httpPerform(r);
    return Json::parse(resp.body, nullptr, false);
}

// Raw signed GET with a caller-chosen signData (to prove the mock really checks the signature).
static Json rawSigned(const std::string& path, const std::string& query, const std::string& signData,
                      const std::string& token) {
    HttpRequest r;
    r.url = g_server + path + (query.empty() ? "" : "?" + query);
    r.headers = {{"Authx", FnClient::makeAuthx(path, signData)},
                 {"Authorization", token},
                 {"Cookie", "mode=relay; Trim-MC-token=" + token}};
    HttpResponse resp = httpPerform(r);
    return Json::parse(resp.body, nullptr, false);
}

static int selftest() {
    std::string home = "/tmp/niutv-selftest-" + std::to_string(getpid());
    setenv("NIUTV_HOME", home.c_str(), 1);
    Config::instance().load();

    section("crypto + helpers");
    CHECK(md5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(md5Hex("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6");
    CHECK(md5Hex(std::string(1000, 'a')) == "cabe45dcc9ae5b66ba86600cca6b8ba8");
    CHECK(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256Hex("test123") == "ecd71870d1963316a97e3ac3408c9835ad8cf0f3c1bc703527c30265534f75ae");
    CHECK(FnClient::normalizeServer("192.168.1.5:5666") == "http://192.168.1.5:5666");
    CHECK(FnClient::normalizeServer("  \"192.168.1.5\xEF\xBC\x9A" "5666/\" ") == "http://192.168.1.5:5666");
    CHECK(FnClient::normalizeServer("HTTPS://nas.local:8000/v/login?x=1") == "HTTPS://nas.local:8000");
    CHECK(FnClient::normalizeServer("http://a.b:80/") == "http://a.b:80");
    CHECK(FnClient::hostOf("https://nas.local:8000/x") == "nas.local");
    CHECK(FnClient::bodyWithNonce(Json::object(), "123456") == "{\"nonce\":\"123456\"}");
    CHECK(FnClient::bodyWithNonce(Json{{"a", 1}}, "123456") == "{\"a\":1,\"nonce\":\"123456\"}");
    CHECK(FnClient::rand6().size() == 6);
    CHECK(FnClient::makeAuthx("/p", "", "111111", 1700000000000LL) ==
          "nonce=111111&timestamp=1700000000000&sign=" +
              md5Hex("NDzZTVxnRKP8Z0jXg1VAMonaG8akvh_/p_111111_1700000000000_" + md5Hex("") +
                     "_16CCEB3D-AB42-077D-36A1-F355324E4237"));

    section("mock server reachable, rejects bad signatures");
    Json cfg = mockGet("/__records");
    if (!cfg.is_object()) {
        printf("  FAIL cannot reach mock at %s (start it: python3 tools/mock_server/server.py)\n", g_server.c_str());
        return 1;
    }
    mockGet("/__reset");
    mockGet("/__config?v2=1");
    mockGet("/__flaky?n=0");
    Json r = rawSigned("/v/api/v1/sys/version", "", "", "");
    CHECK(r.value("code", -9) == 0, "valid empty-body signature accepted");
    {   // wrong signData
        Json bad = rawSigned("/v/api/v1/sys/version", "", "tamper", "");
        CHECK(bad.value("code", -9) == 5000, "tampered signature must give 5000");
        // query sorted vs unsorted
        Json unsorted = rawSigned("/v/api/v1/sys/version", "z=1&q=x", "z=1&q=x", "");
        CHECK(unsorted.value("code", -9) == 5000, "unsorted query signing must be rejected");
        Json sorted = rawSigned("/v/api/v1/sys/version", "z=1&q=x", "q=x&z=1", "");
        CHECK(sorted.value("code", -9) == 0, "sorted query signing accepted");
        HttpRequest nr;
        nr.url = g_server + "/v/api/v1/sys/version";
        CHECK(Json::parse(httpPerform(nr).body, nullptr, false).value("code", -9) == 5000, "missing Authx");
    }

    section("login errors");
    FnClient bad;
    FnError::Kind k;
    std::string e = errOf([&] { bad.login(g_server, "test", "wrong"); }, &k);
    CHECK(k == FnError::Auth && e.find("账号或密码错误") != std::string::npos, "got: %s", e.c_str());
    e = errOf([&] { bad.login("http://127.0.0.1:1", "test", "test123"); }, &k);
    CHECK(k == FnError::Network && e.find("网络错误") == 0, "got: %s", e.c_str());
    e = errOf([&] { bad.login(g_server, "", ""); }, &k);
    CHECK(k == FnError::Auth, "got: %s", e.c_str());
    {   // a web page instead of the API -> version / address message
        FnClient c2;
        c2.setServer(g_server);
        HttpRequest hr;
        hr.url = g_server + "/";
        HttpResponse hresp = httpPerform(hr);
        CHECK(hresp.header("content-type").find("text/html") != std::string::npos);
    }

    section("login (v2) + session");
    std::string tok;
    {
        connectClient();
        g_client.forgetCredentials();
        g_client.clearSession();
        tok = g_client.login(g_server, g_user, g_pass);
        CHECK(tok.size() == 32, "token=%s", tok.c_str());
        CHECK(Config::instance().get().token == tok, "token persisted");
        Json cfgj = g_client.sysConfig();
        CHECK(jStr(cfgj, {"server_name"}).find("飞牛影视") != std::string::npos);
        CHECK(jStr(g_client.sysVersion(), {"version"}) == "0.9.7");
        CHECK(jStr(g_client.userInfo(), {"username"}) == "test");
        Json rec = mockGet("/__records");
        CHECK(rec["logins"].size() >= 1 && rec["logins"].back()["api"] == "v2" && rec["logins"].back()["ok"] == true);
        CHECK(rec["cookie_echo"].get<int>() >= 1, "gateway cookie echoed back");
    }

    section("login v1 fallback");
    {
        mockGet("/__config?v2=0");
        FnClient c1;
        std::string t1 = c1.login(g_server, g_user, g_pass);
        CHECK(t1.size() == 32 && t1 != tok);
        Json rec = mockGet("/__records");
        CHECK(rec["logins"].back()["api"] == "v1" && rec["logins"].back()["ok"] == true);
        CHECK(c1.libraries().size() == 2);
        mockGet("/__config?v2=1");
    }

    section("libraries / items / search");
    auto libs = g_client.libraries();
    CHECK(libs.size() == 2);
    std::string movieLib, tvLib;
    for (auto& l : libs) (l.category == "Movie" ? movieLib : tvLib) = l.guid;
    CHECK(!movieLib.empty() && !tvLib.empty());
    ItemQuery q;
    q.ancestorGuid = movieLib;
    q.pageSize = 12;
    ItemPage p1 = g_client.items(q);
    CHECK(p1.total == 30 && p1.items.size() == 12, "total=%d n=%zu", p1.total, p1.items.size());
    q.page = 3;
    ItemPage p3 = g_client.items(q);
    CHECK(p3.items.size() == 6);
    q.page = 1;
    q.sortColumn = "sort_title";
    q.sortType = "ASC";
    q.pageSize = 30;
    ItemPage all = g_client.items(q);
    CHECK(all.items.size() == 30 && std::is_sorted(all.items.begin(), all.items.end(),
                                                    [](auto& a, auto& b) { return a.title < b.title; }));
    CHECK(!all.items[0].poster.empty() && all.items[0].type == "Movie" && all.items[0].rating > 0 &&
          all.items[0].year.size() == 4);
    ItemQuery tq;
    tq.ancestorGuid = tvLib;
    ItemPage tvp = g_client.items(tq);
    CHECK(tvp.total == 12 && tvp.items[0].type == "TV" && tvp.items[0].seasons == 2 && tvp.items[0].episodes >= 16);
    auto hits = g_client.search("星");
    CHECK(!hits.empty());
    CHECK(g_client.search("a b&c=d é").empty(), "special chars in signed query");

    section("detail / seasons / episodes / persons");
    MediaItem series = tvp.items[0];
    MediaItem det = g_client.itemDetail(series.guid);
    CHECK(det.guid == series.guid && !det.overview.empty());
    CHECK(!errOf([&] { g_client.itemDetail(std::string(32, '0')); }).empty(), "unknown item must error");
    auto seasons = g_client.seasons(series.guid);
    CHECK(seasons.size() == 2 && seasons[0].number == 1 && seasons[1].number == 2);
    auto eps = g_client.episodes(seasons[0].guid);
    CHECK(eps.size() >= 8 && eps.size() <= 12 && eps[0].type == "Episode" && eps[0].episodeNumber == 1 &&
              eps[0].seasonNumber == 1 && eps[0].tvTitle == series.title,
          "eps=%zu", eps.size());
    auto persons = g_client.persons(series.guid);
    CHECK(persons.size() == 5 && !persons[0].name.empty());

    section("play info / stream / range");
    MediaItem ep = eps[1];
    PlayInfo pi = g_client.playInfo(ep.guid);
    CHECK(pi.itemGuid == ep.guid && pi.mediaGuid.size() == 32 && pi.audioGuid.size() == 32 && pi.ts == 0);
    CHECK(pi.item.title == ep.title && pi.item.seasonNumber == 1 && pi.item.episodeNumber == 2);
    PlayInfo piSeries = g_client.playInfo(series.guid);  // series -> first episode
    CHECK(piSeries.item.type == "Episode" && piSeries.item.episodeNumber == 1);
    StreamInfo si = g_client.stream(pi.mediaGuid);
    CHECK(si.videoCodec == "h264" && si.width == 1280 && si.height == 720);
    CHECK(si.audio.size() == 2 && si.audio[0].language == "chi" && si.audio[1].language == "eng" &&
          si.audio[0].codec == "aac" && si.audio[0].channels == 2);
    CHECK(si.subtitles.size() == 2 && si.subtitles[0].codec == "mov_text");
    CHECK(si.qualities.size() == 3 && si.qualities[0].label() == "1080P 5.0Mbps", "label=%s",
          si.qualities.empty() ? "" : si.qualities[0].label().c_str());
    CHECK(si.size > 1000000 && si.fileName == "test.mp4");
    CHECK(!errOf([&] { g_client.stream(std::string(32, 'f')); }).empty());
    PlaySource src = g_client.playSource(pi.mediaGuid);
    CHECK(src.url == g_server + "/v/api/v1/media/range/" + pi.mediaGuid);
    {
        bool hasAuth = false, hasCookie = false;
        for (auto& h : src.headers) {
            if (h.first == "Authorization" && h.second == g_client.token()) hasAuth = true;
            if (h.first == "Cookie" && h.second.find("Trim-MC-token=" + g_client.token()) != std::string::npos &&
                h.second.find("mode=relay") == 0)
                hasCookie = true;
        }
        CHECK(hasAuth && hasCookie, "mpv headers");
        HttpRequest rr;
        rr.url = src.url;
        rr.headers = src.headers;
        rr.headers.push_back({"Range", "bytes=0-1048575"});
        rr.maxBytes = 2u << 20;
        HttpResponse resp = httpPerform(rr);
        CHECK(resp.status == 206 && resp.body.size() == 1048576, "status=%ld size=%zu", resp.status, resp.body.size());
        CHECK(resp.body.compare(4, 4, "ftyp") == 0, "mp4 header");
        CHECK(resp.header("content-range").find("bytes 0-1048575/") == 0 && resp.header("accept-ranges") == "bytes");
        rr.headers.back().second = "bytes=-100";  // suffix range
        resp = httpPerform(rr);
        CHECK(resp.status == 206 && resp.body.size() == 100);
        HttpRequest noauth;
        noauth.url = src.url;
        CHECK(httpPerform(noauth).status == 401, "media needs a token");
    }

    section("images");
    {
        HttpResponse ir = g_client.fetch(g_client.imageUrl(ep.poster, 300));
        CHECK(ir.status == 200 && ir.body.size() > 1000 && sniffImage(ir.body) != ImageFormat::Unknown,
              "status=%ld", ir.status);
        ImageCache& ic = ImageCache::instance();
        ic.init(&g_client, home + "/images");
        ic.clearMemory();
        std::string err;
        ImageData a = ic.get(all.items[0].poster, 300, &err);
        CHECK(a && a->size() > 1000, "%s", err.c_str());
        Json before = mockGet("/__records");
        ImageData b = ic.get(all.items[0].poster, 300);
        CHECK(a == b, "second read comes from the memory cache");
        ic.clearMemory();
        ImageData c = ic.get(all.items[0].poster, 300);
        CHECK(c && *c == *a, "disk cache");
        CHECK(mockGet("/__records")["img_hits"] == before["img_hits"], "no network for cached images");
        CHECK(!ic.get("/aa/bb/nothere.jpg", 300, &err) && !err.empty(), "404 image -> null");
        // concurrent async fetches
        std::atomic<int> done{0};
        for (int i = 0; i < 10; i++)
            ic.getAsync(all.items[i].poster, 200, nullptr, [&](ImageData d) { if (d) done++; });
        for (int i = 0; i < 100 && done < 10; i++) usleep(100000);
        CHECK(done == 10, "async images %d/10", done.load());
    }

    section("webp posters / transcode / external subtitles");
    {
        int nWebp = 0, nJpg = 0, bad = 0;
        for (auto& m : all.items) {
            ImageData d = ImageCache::instance().get(m.poster, 300);
            if (!d) { bad++; continue; }
            ImageFormat f = sniffImage(*d);
            if (f == ImageFormat::Webp) {
                nWebp++;
                int w = 0, h = 0;
                std::vector<uint8_t> px;
                if (!decodeWebp(*d, w, h, px) || w != 600 || h != 900 || px.size() != (size_t)w * h * 4) bad++;
                // the gradient poster is not blank
                else if (px[0] == px[(size_t)w * h * 2] && px[1] == px[(size_t)w * h * 2 + 1] && px[2] == px[(size_t)w * h * 2 + 2]) bad++;
            } else if (f == ImageFormat::Jpeg) nJpg++;
            else bad++;
        }
        CHECK(nWebp >= 10 && nJpg >= 10 && bad == 0, "webp=%d jpg=%d bad=%d", nWebp, nJpg, bad);
        CHECK(sniffImage("garbage") == ImageFormat::Unknown);
        int w, h;
        std::vector<uint8_t> px;
        CHECK(!decodeWebp("RIFFxxxxWEBPjunk", w, h, px), "corrupt webp rejected");

        Quality q480;
        for (auto& qq : si.qualities) if (qq.resolution == "480") q480 = qq;
        CHECK(q480.bitrate == 1500000 && !si.videoGuid.empty() && si.resolutionType == "720");
        std::string hls = g_client.transcodeUrl(si, q480, pi.audioGuid, "", 0);
        CHECK(hls.find("/v/media/") != std::string::npos && hls.find("preset.m3u8") != std::string::npos, "%s", hls.c_str());
        HttpRequest hr;
        hr.url = hls;
        hr.headers = g_client.playSource(pi.mediaGuid).headers;
        HttpResponse pl = httpPerform(hr);
        CHECK(pl.status == 200 && pl.body.rfind("#EXTM3U", 0) == 0 && pl.body.find("seg0.ts") != std::string::npos);
        hr.url = hls.substr(0, hls.rfind('/') + 1) + "seg0.ts";
        CHECK(httpPerform(hr).body.size() > 1000, "segment");
        hr.headers.clear();
        CHECK(httpPerform(hr).status == 401, "hls needs a token");
        Json rec = mockGet("/__records");
        CHECK(rec["plays"].size() == 1 && rec["plays"][0]["resolution"] == "480" &&
              rec["plays"][0]["video_encoder"] == "h264" && rec["plays"][0]["audio_guid"] == pi.audioGuid);
        CHECK(si.subtitles.size() == 2 && si.subtitles[1].external && !si.subtitles[0].external);
        HttpResponse sub = g_client.fetch(g_client.subtitleUrl(si.subtitles[1].guid));
        CHECK(sub.status == 200 && sub.body.find("外挂字幕测试") != std::string::npos);
    }

    section("progress / records / watched");
    {
        mockGet("/__reset");
        CHECK(!g_client.recordProgress(pi, 0, 60), "ts<=0 is not reported");
        CHECK(g_client.recordProgress(pi, 20, 60));
        Json rec = mockGet("/__records");
        CHECK(rec["records"].size() == 1);
        auto& r0 = rec["records"][0];
        CHECK(r0["item_guid"] == pi.itemGuid && r0["media_guid"] == pi.mediaGuid && r0["video_guid"] == pi.videoGuid &&
              r0["audio_guid"] == pi.audioGuid && r0["subtitle_guid"] == pi.subtitleGuid && r0["ts"] == 20 &&
              r0["duration"] == 60 && r0["play_link"] == "127.0.0.1");
        auto cont = g_client.playList();
        CHECK(cont.size() == 1 && cont[0].guid == pi.itemGuid && cont[0].ts == 20 && cont[0].progress() > 0.3f);
        CHECK(g_client.playInfo(ep.guid).ts == 20, "resume position from play/info");
        CHECK(g_client.recordProgress(pi, 59, 60));
        CHECK(g_client.playList().empty(), "finished item leaves continue-watching");
        CHECK(g_client.episodes(seasons[0].guid)[1].watched, "episode shows watched");
        MediaItem other = eps[2];
        g_client.markWatched(other.guid);
        rec = mockGet("/__records");
        CHECK(rec["records"].size() == 2 && rec["watched"].size() == 1 && rec["watched"][0] == other.guid);
        CHECK(rec["bad_sign"] == 0, "no signature failures so far");
    }

    section("flaky 5000 retry");
    {
        mockGet("/__flaky?n=2");
        CHECK(g_client.libraries().size() == 2, "recovers after two 5000 answers");
        mockGet("/__flaky?n=9");
        e = errOf([&] { g_client.libraries(); }, &k);
        CHECK(!e.empty() && k == FnError::Server && e.find("签名") != std::string::npos, "got: %s", e.c_str());
        mockGet("/__flaky?n=0");
        CHECK(g_client.libraries().size() == 2);
    }

    section("token expiry -> auto re-login");
    {
        mockGet("/__reset");
        std::string old = g_client.token();
        mockGet("/__expire");
        CHECK(g_client.libraries().size() == 2, "call survives expiry");
        CHECK(g_client.token() != old && Config::instance().get().token == g_client.token(), "new token saved");
        Json rec = mockGet("/__records");
        CHECK(rec["expired_hits"] == 1 && rec["logins"].size() == 1 && rec["logins"][0]["ok"] == true);
        // image path survives expiry too
        mockGet("/__expire");
        CHECK(g_client.fetch(g_client.imageUrl(ep.poster, 100)).status == 200, "image fetch re-logs in");
        // many threads at once -> one re-login
        mockGet("/__reset");
        mockGet("/__expire");
        std::atomic<int> okc{0};
        std::vector<std::thread> th;
        for (int i = 0; i < 8; i++)
            th.emplace_back([&] {
                try {
                    if (g_client.libraries().size() == 2) okc++;
                } catch (const FnError& ex) { printf("  thread error: %s [%s]\n", ex.what(), ex.detail.c_str()); }
            });
        for (auto& t : th) t.join();
        rec = mockGet("/__records");
        CHECK(okc == 8, "ok=%d", okc.load());
        CHECK(rec["logins"].size() == 1, "exactly one re-login, got %zu", rec["logins"].size());
        // no saved credentials -> Expired error + callback
        FnClient nocred;
        nocred.setServer(g_server);
        nocred.setToken(g_client.token());
        bool called = false;
        nocred.onSessionExpired = [&] { called = true; };
        mockGet("/__expire");
        e = errOf([&] { nocred.libraries(); }, &k);
        CHECK(k == FnError::Expired && e.find("登录已过期") != std::string::npos && called, "got: %s", e.c_str());
        // saved password changed on the server side -> re-login fails -> Expired
        FnClient stale;
        stale.setServer(g_server);
        stale.setToken("deadbeef");
        stale.setCredentials("test", "changed");
        e = errOf([&] { stale.libraries(); }, &k);
        CHECK(k == FnError::Expired, "got: %s", e.c_str());
        g_client.login(g_server, g_user, g_pass);
    }

    section("diagnostics + log");
    {
        Config::instance().update([](Settings& st) { st.verboseLog = true; });
        log::setVerbose(true);
        auto steps = runDiagnostics(g_client, nullptr);
        int failed = 0;
        for (auto& st : steps) {
            if (!st.ok && !st.skipped) failed++;
            printf("    %s %s: %s (%d ms)\n", st.ok ? "OK  " : st.skipped ? "SKIP" : "FAIL", st.name.c_str(), st.message.c_str(), st.ms);
        }
        CHECK(steps.size() == 11 && failed == 0, "steps=%zu failed=%d", steps.size(), failed);
        std::string logText;
        readFile(log::path(), logText);
        CHECK(logText.find("api GET /v/api/v1/mediadb/list http=200") != std::string::npos, "api calls are logged");
        CHECK(logText.find("diagnostics: ") != std::string::npos && logText.find("body: {") != std::string::npos, "verbose bodies");
        CHECK(logText.find(g_client.token()) == std::string::npos && logText.find("test123") == std::string::npos, "no secrets in the log");
        mockGet("/__flaky?n=0");
        std::string bad = errOf([&] { g_client.itemDetail(std::string(32, '1')); });
        readFile(log::path(), logText);
        CHECK(!bad.empty() && logText.find("WARN") != std::string::npos, "failures are logged as WARN");
        // tolerant parsing: strings for numbers, missing fields, junk types
        Json weird = {{"guid", 5}, {"title", nullptr}, {"vote_average", "7.5"}, {"duration", "120"}, {"type", 42},
                      {"season_number", "x"}, {"poster", Json::array({Json::object({{"path", "/a.webp"}, {"width", "100"}})})}};
        MediaItem m = MediaItem::from(weird);
        CHECK(m.guid == "5" && m.rating == 7.5 && m.duration == 120 && m.title == "未命名" && m.poster == "/a.webp");
        CHECK(MediaItem::from(Json::array()).title == "未命名" && PlayInfo::from(Json()).mediaGuid.empty() &&
              StreamInfo::from(Json(5), "x").audio.empty());
    }

    section("config");
    {
        Config::instance().update([](Settings& s) { s.quality = "720"; s.hwdec = false; s.password = "pw"; });
        Config::instance().load();
        Settings s = Config::instance().get();
        CHECK(s.quality == "720" && !s.hwdec && s.password == "pw" && s.server == g_server);
        Config::instance().clearLogin();
        CHECK(Config::instance().get().token.empty() && Config::instance().get().password.empty());
    }

    printf("\n%d checks passed, %d failed\n", g_nok, g_fail);
    printf(g_fail ? "SELFTEST FAILED\n" : "SELFTEST PASSED\n");
    std::string rm = "rm -rf " + home;
    if (system(rm.c_str())) {}
    return g_fail ? 1 : 0;
}

// ======================================================================= commands
static int usage() {
    fprintf(stderr,
            "usage: niutv_cli [--server URL] [--user U] [--pass P] <command>\n"
            "  login | libs | list <lib-index|guid> [page] | detail <guid> | play <guid> | diag | selftest\n");
    return 2;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--server" && i + 1 < argc) g_server = FnClient::normalizeServer(argv[++i]);
        else if (a == "--user" && i + 1 < argc) g_user = argv[++i];
        else if (a == "--pass" && i + 1 < argc) g_pass = argv[++i];
        else args.push_back(a);
    }
    if (args.empty()) return usage();
    httpGlobalInit();
    const std::string cmd = args[0];
    if (cmd == "selftest") return selftest();

    try {
        connectClient();
        if (cmd == "login" || !g_client.loggedIn()) {
            g_client.login(g_server, g_user, g_pass);
            printf("logged in as %s, token %s\n", g_user.c_str(), g_client.token().c_str());
            if (cmd == "login") return 0;
        }
        if (cmd == "libs") {
            int i = 0;
            for (auto& l : g_client.libraries()) printf("[%d] %s  %s  (%s)\n", i++, l.guid.c_str(), l.title.c_str(), l.category.c_str());
        } else if (cmd == "list" && args.size() >= 2) {
            std::string g = args[1];
            auto libs = g_client.libraries();
            if (g.size() < 5 && atoi(g.c_str()) < (int)libs.size()) g = libs[atoi(g.c_str())].guid;
            ItemQuery q;
            q.ancestorGuid = g;
            q.page = args.size() > 2 ? atoi(args[2].c_str()) : 1;
            q.pageSize = 20;
            ItemPage p = g_client.items(q);
            printf("total %d, page %d\n", p.total, q.page);
            for (auto& m : p.items) printItem(m);
        } else if (cmd == "detail" && args.size() >= 2) {
            MediaItem m = g_client.itemDetail(args[1]);
            printItem(m);
            printf("rating %.1f  released %s\n%s\n", m.rating, m.releaseDate.c_str(), m.overview.c_str());
            if (m.type == "TV")
                for (auto& s : g_client.seasons(m.guid)) {
                    printf("-- %s (%s)\n", s.title.c_str(), s.guid.c_str());
                    for (auto& e : g_client.episodes(s.guid)) printItem(e);
                }
        } else if (cmd == "diag") {
            auto steps = runDiagnostics(g_client, [](const DiagStep& st) {
                printf("%s %s: %s (%d ms)\n", st.ok ? "OK  " : st.skipped ? "SKIP" : "FAIL", st.name.c_str(), st.message.c_str(), st.ms);
            });
            printf("%s\n", diagSummary(steps).c_str());
        } else if (cmd == "play" && args.size() >= 2) {
            PlayInfo pi = g_client.playInfo(args[1]);
            StreamInfo si = g_client.stream(pi.mediaGuid);
            PlaySource src = g_client.playSource(pi.mediaGuid);
            printf("%s  resume %s\nmedia %s  %s %dx%d\n", pi.item.title.c_str(), fmtTime(pi.ts).c_str(),
                   pi.mediaGuid.c_str(), si.videoCodec.c_str(), si.width, si.height);
            for (auto& a : si.audio) printf("  audio %d: %s\n", a.index, a.label().c_str());
            for (auto& a : si.subtitles) printf("  sub   %d: %s\n", a.index, a.label().c_str());
            for (auto& qy : si.qualities) printf("  quality: %s\n", qy.label().c_str());
            printf("url %s\n", src.url.c_str());
            for (auto& h : src.headers) printf("  header %s: %s\n", h.first.c_str(), h.second.c_str());
            HttpRequest rr;
            rr.url = src.url;
            rr.headers = src.headers;
            rr.headers.push_back({"Range", "bytes=0-1048575"});
            HttpResponse resp = httpPerform(rr);
            printf("range 0-1MB -> HTTP %ld, %zu bytes\n", resp.status, resp.body.size());
            printf("record -> %s\n", g_client.recordProgress(pi, 10, si.size ? 60 : 60) ? "ok" : "failed");
        } else {
            return usage();
        }
    } catch (const FnError& e) {
        fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
