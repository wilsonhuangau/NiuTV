#include "core/fnapi.hpp"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <random>

#include "core/crypto.hpp"
#include "core/log.hpp"

namespace fn {

// Public client credentials built into the official fnOS web client (see FnApi.kt).
static const char* API_KEY = "NDzZTVxnRKP8Z0jXg1VAMonaG8akvh";
static const char* API_SECRET = "16CCEB3D-AB42-077D-36A1-F355324E4237";

static const char* ERR_EXPIRED = "登录已过期，请重新登录";

// ------------------------------------------------------------------ helpers
static std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static std::string trimChars(std::string s, const std::string& chars) {
    size_t a = 0, b = s.size();
    while (a < b && chars.find(s[a]) != std::string::npos) a++;
    while (b > a && chars.find(s[b - 1]) != std::string::npos) b--;
    return s.substr(a, b - a);
}

static bool startsWithNoCase(const std::string& s, const char* p) {
    size_t n = strlen(p);
    return s.size() >= n && lower(s.substr(0, n)) == p;
}

static std::string urlEncode(const std::string& v) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : v) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '*') o.push_back((char)c);
        else if (c == ' ') o.push_back('+');
        else { o.push_back('%'); o.push_back(hex[c >> 4]); o.push_back(hex[c & 15]); }
    }
    return o;
}

std::string FnClient::normalizeServer(const std::string& input) {
    std::string s = input;
    // full-width colon U+FF1A -> ':'
    for (size_t p; (p = s.find("\xEF\xBC\x9A")) != std::string::npos;) s.replace(p, 3, ":");
    s = trimChars(s, " \t\r\n\"'");
    if (s.empty()) return "";
    if (!startsWithNoCase(s, "http://") && !startsWithNoCase(s, "https://")) s = "http://" + s;
    auto idx = s.find("://");
    if (idx != std::string::npos) {
        std::string rest = s.substr(idx + 3);
        auto slash = rest.find('/');
        if (slash != std::string::npos) s = s.substr(0, idx + 3) + rest.substr(0, slash);
    }
    return trimChars(s, "/");
}

std::string FnClient::hostOf(const std::string& server) {
    std::string s = normalizeServer(server);
    auto p = s.find("://");
    std::string rest = p == std::string::npos ? s : s.substr(p + 3);
    rest = rest.substr(0, rest.find('/'));
    // IPv6 literal [::1]:5666 -> keep brackets content out of the ':' split
    if (!rest.empty() && rest[0] == '[') {
        auto e = rest.find(']');
        return e == std::string::npos ? rest : rest.substr(0, e + 1);
    }
    return rest.substr(0, rest.find(':'));
}

static std::string hostKey(const std::string& url) {
    auto p = url.find("://");
    std::string rest = p == std::string::npos ? url : url.substr(p + 3);
    return lower(rest.substr(0, rest.find('/')));
}

std::string FnClient::rand6() {
    // No thread_local here: on Switch, GCC's TLS reads TPIDR_EL0, which libnx leaves at 0,
    // so a thread_local in a worker thread is a null dereference (crashed login on hardware).
    // std::random_device is also unreliable on newlib, so seed from the clocks.
    static std::mutex m;
    static std::mt19937 rng{static_cast<std::mt19937::result_type>(
        std::chrono::steady_clock::now().time_since_epoch().count() ^
        std::chrono::system_clock::now().time_since_epoch().count())};
    std::lock_guard<std::mutex> lk(m);
    return std::to_string(std::uniform_int_distribution<int>(100000, 999999)(rng));
}

std::string FnClient::makeAuthx(const std::string& path, const std::string& signData, const std::string& nonceIn,
                                long long tsIn) {
    std::string nonce = nonceIn.empty() ? rand6() : nonceIn;
    long long ts = tsIn ? tsIn
                        : std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::system_clock::now().time_since_epoch())
                              .count();
    std::string sign = md5Hex(std::string(API_KEY) + "_" + path + "_" + nonce + "_" + std::to_string(ts) + "_" +
                              md5Hex(signData) + "_" + API_SECRET);
    return "nonce=" + nonce + "&timestamp=" + std::to_string(ts) + "&sign=" + sign;
}

std::string FnClient::bodyWithNonce(const Json& body, const std::string& nonce) {
    std::string s = body.is_object() ? body.dump() : "{}";
    std::string tail = "\"nonce\":\"" + nonce + "\"}";
    if (s == "{}") return "{" + tail;
    s.pop_back();
    return s + "," + tail;
}

// ------------------------------------------------------------------ session
void FnClient::setServer(const std::string& server) {
    std::lock_guard<std::mutex> l(mu_);
    server_ = normalizeServer(server);
    base_ = server_;
}
void FnClient::setToken(const std::string& t) {
    std::lock_guard<std::mutex> l(mu_);
    token_ = t;
}
void FnClient::setCredentials(const std::string& u, const std::string& p) {
    std::lock_guard<std::mutex> l(mu_);
    user_ = u;
    pass_ = p;
}
std::string FnClient::server() const { std::lock_guard<std::mutex> l(mu_); return server_; }
std::string FnClient::baseUrl() const { std::lock_guard<std::mutex> l(mu_); return base_.empty() ? server_ : base_; }
std::string FnClient::token() const { std::lock_guard<std::mutex> l(mu_); return token_; }
std::string FnClient::username() const { std::lock_guard<std::mutex> l(mu_); return user_; }
void FnClient::clearSession() {
    {
        std::lock_guard<std::mutex> l(mu_);
        token_.clear();
    }
    std::lock_guard<std::mutex> l(cookieMu_);
    cookies_.clear();
}
void FnClient::forgetCredentials() {
    std::lock_guard<std::mutex> l(mu_);
    user_.clear();
    pass_.clear();
}

void FnClient::captureCookies(const std::string& url, const std::vector<std::string>& setCookies) {
    std::lock_guard<std::mutex> l(cookieMu_);
    auto& store = cookies_[hostKey(url)];
    for (auto& raw : setCookies) {
        std::string first = raw.substr(0, raw.find(';'));
        auto eq = first.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string name = trimChars(first.substr(0, eq), " "), value = trimChars(first.substr(eq + 1), " ");
        if (value.empty() || lower(raw).find("max-age=0") != std::string::npos) store.erase(name);
        else store[name] = value;
    }
}

std::string FnClient::cookieHeader(const std::string& url, const std::string& token) const {
    std::string c = "mode=relay";
    if (!token.empty()) c += "; Trim-MC-token=" + token;
    std::lock_guard<std::mutex> l(cookieMu_);
    auto it = cookies_.find(hostKey(url));
    if (it != cookies_.end())
        for (auto& kv : it->second) {
            std::string k = lower(kv.first);
            if (k == "trim-mc-token" || k == "mode") continue;
            c += "; " + kv.first + "=" + kv.second;
        }
    return c;
}

// ------------------------------------------------------------------ requests
Json FnClient::callOnce(const std::string& path, const std::string& method, const Json* body,
                        const std::vector<std::pair<std::string, std::string>>& queryIn, const std::string& token) {
    std::string base = baseUrl();
    if (base.empty()) throw FnError(FnError::Network, "网络错误：还没有设置服务器地址");
    std::string methodPath = path;
    std::string up = method;
    for (auto& c : up) c = (char)toupper((unsigned char)c);
    bool hasBody = up == "POST" || up == "PUT" || up == "PATCH" || (up == "DELETE" && body);
    auto query = queryIn;
    std::stable_sort(query.begin(), query.end(), [](auto& a, auto& b) { return a.first < b.first; });

    int attempt = 0;
    while (true) {
        if (++attempt > 6) throw FnError(FnError::Server, "请求重定向次数过多");

        std::string bodyStr;
        if (hasBody) bodyStr = bodyWithNonce(body ? *body : Json::object(), rand6());
        std::string signData;
        if (!query.empty()) {
            for (size_t i = 0; i < query.size(); i++) signData += (i ? "&" : "") + query[i].first + "=" + query[i].second;
        } else {
            signData = bodyStr;
        }
        std::string url = base + methodPath;
        if (!query.empty()) {
            url += "?";
            for (size_t i = 0; i < query.size(); i++)
                url += (i ? "&" : "") + urlEncode(query[i].first) + "=" + urlEncode(query[i].second);
        }

        HttpRequest req;
        req.method = up;
        req.url = url;
        req.body = bodyStr;
        req.retries = 1;  // one more try on connect / transfer failures
        req.headers = {{"Content-Type", "application/json"},
                       {"Authorization", token},
                       {"Authx", makeAuthx(methodPath, signData)},
                       {"Cookie", cookieHeader(url, token)},
                       {"x-trim-client", "web"},
                       {"x-trim-client-version", "616"},
                       {"User-Agent", kUserAgent}};
        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = httpPerform(req);
        int ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        const bool secret = methodPath.find("login") != std::string::npos;  // never log token-bearing bodies
        if (!resp.transportOk()) {
            log::warn("api " + up + " " + methodPath + " transport error: " + resp.error + " (" + std::to_string(ms) + " ms)");
            if (resp.timedOut) throw FnError(FnError::Timeout, "网络错误：连接超时，NAS 没有响应", 0, resp.error);
            if (resp.cancelled) throw FnError(FnError::Cancelled, "已取消");
            throw FnError(FnError::Network, "网络错误：无法连接服务器（" + resp.error + "）", 0, resp.error);
        }
        captureCookies(url, resp.setCookies);

        long st = resp.status;
        if (st == 301 || st == 302 || st == 303 || st == 307 || st == 308) {
            std::string loc = resp.header("location");
            if (loc.empty()) throw FnError(FnError::Server, "服务器重定向异常");
            auto si = loc.find("://");
            if (si != std::string::npos && si > 0) {
                std::string after = loc.substr(si + 3);
                auto he = after.find('/');
                if (he != std::string::npos) {
                    base = loc.substr(0, si + 3) + after.substr(0, he);
                    methodPath = after.substr(he);
                } else {
                    base = loc;
                    methodPath = "/";
                }
            } else {
                methodPath = loc;
            }
            // Re-sign for the new path; sorted query is dropped by redirect targets anyway.
            continue;
        }
        if (st == 401) throw FnError(FnError::Expired, ERR_EXPIRED, -2);

        std::string line = "api " + up + " " + methodPath + " http=" + std::to_string(st) + " " + std::to_string(ms) + " ms";
        if (lower(resp.header("content-type")).find("text/html") != std::string::npos) {
            log::warn(line + " HTML response: " + log::clip(resp.body, 2048));
            throw FnError(FnError::Version,
                          "服务器版本不支持，或地址/端口填错了（HTTP " + std::to_string(st) + "，返回的是网页而不是接口数据）");
        }
        Json j = Json::parse(resp.body, nullptr, false);
        if (j.is_discarded() || !j.is_object()) {
            log::warn(line + " not JSON: " + log::clip(resp.body, 2048));
            throw FnError(FnError::Version, "服务器版本不支持（HTTP " + std::to_string(st) + "，返回的不是 JSON）");
        }

        int apiCode = -1;
        if (j.contains("code")) {
            const Json& c = j["code"];
            if (c.is_number()) apiCode = (int)c.get<double>();
            else if (c.is_string()) apiCode = atoi(c.get<std::string>().c_str());
        }
        line += " code=" + std::to_string(apiCode);
        if (apiCode != 0) log::warn(line + " body: " + log::clip(resp.body, 2048));
        else if (log::verbose() && !secret) log::info(line + " body: " + log::clip(resp.body, 4096));
        else log::info(line);
        if (apiCode == 5000) {  // flaky signature check: retry
            if (attempt >= 3) throw FnError(FnError::Server, "签名校验失败（invalid sign）", 5000);
            continue;
        }
        if (apiCode != 0) {
            std::string msg = jStr(j, {"msg", "message"});
            if (apiCode == -2 || lower(msg).find("auth expired") != std::string::npos ||
                msg.find("会话过期") != std::string::npos)
                throw FnError(FnError::Expired, ERR_EXPIRED, -2, msg);
            throw FnError(FnError::Server, msg.empty() ? "服务器返回错误（code " + std::to_string(apiCode) + "）" : msg,
                          apiCode, msg);
        }
        if (base != baseUrl()) {
            std::lock_guard<std::mutex> l(mu_);
            base_ = base;  // e.g. port 80 -> real port; keep for media / image URLs
        }
        return j.contains("data") ? j["data"] : Json();
    }
}

bool FnClient::relogin(const std::string& failedToken) {
    std::lock_guard<std::mutex> rl(reloginMu_);
    std::string srv, u, p;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (token_ != failedToken) return true;  // somebody else already refreshed it
        srv = server_;
        u = user_;
        p = pass_;
    }
    if (u.empty()) return false;
    try {
        doLogin(srv, u, p);
        return true;
    } catch (const FnError&) {
        return false;
    }
}

Json FnClient::call(const std::string& path, const std::string& method, const Json* body,
                    const std::vector<std::pair<std::string, std::string>>& query) {
    std::string tok = token();
    try {
        return callOnce(path, method, body, query, tok);
    } catch (const FnError& e) {
        if (e.kind != FnError::Expired) throw;
        if (!relogin(tok)) {
            if (onSessionExpired) onSessionExpired();
            throw;
        }
        return callOnce(path, method, body, query, token());
    }
}

HttpResponse FnClient::fetch(const std::string& url, size_t maxBytes, const std::atomic<bool>* cancel) {
    for (int pass = 0; pass < 2; pass++) {
        std::string tok = token();
        HttpRequest req;
        req.url = url;
        req.maxBytes = maxBytes;
        req.cancel = cancel;
        req.followRedirects = true;
        req.retries = 1;
        req.headers = {{"Authorization", tok}, {"Cookie", cookieHeader(url, tok)}, {"User-Agent", kUserAgent}};
        HttpResponse r = httpPerform(req);
        if (r.transportOk()) captureCookies(url, r.setCookies);
        if (!r.transportOk() || r.status >= 400)
            log::warn("fetch " + url.substr(url.find("/v/") == std::string::npos ? 0 : url.find("/v/")) + " http=" + std::to_string(r.status) + " " + r.error);
        if (r.transportOk() && (r.status == 401 || r.status == 403) && pass == 0 && relogin(tok)) continue;
        return r;
    }
    return {};
}

// ------------------------------------------------------------------ login
std::string FnClient::doLogin(const std::string& serverIn, const std::string& user, const std::string& pass) {
    {
        std::lock_guard<std::mutex> l(mu_);
        server_ = normalizeServer(serverIn);
        base_ = server_;
    }
    if (baseUrl().empty()) throw FnError(FnError::Network, "网络错误：请先填写服务器地址");
    if (user.empty() || pass.empty()) throw FnError(FnError::Auth, "账号或密码错误：用户名和密码不能为空");

    auto grab = [](const Json& data) { return data.is_object() ? jStr(data, {"token"}) : std::string(); };

    std::string token;
    FnError v2err(FnError::Server, "");
    bool v2failed = false;
    try {
        Json b = {{"app_name", "trimemedia-web"}, {"username", user}, {"password", sha256Hex(pass)}};
        token = grab(callOnce("/v/api/v2/user/loginByPassword", "POST", &b, {}, ""));
        if (token.empty()) throw FnError(FnError::Server, "登录响应缺少 token");
    } catch (const FnError& e) {
        v2err = e;
        v2failed = true;
    }
    if (v2failed) {
        std::string m = v2err.detail + v2err.what();
        bool fallback = v2err.kind == FnError::Version || v2err.code == -1 || lower(m).find("not implemented") != std::string::npos;
        if (!fallback) {
            if (v2err.kind == FnError::Server)
                throw FnError(FnError::Auth, "账号或密码错误" + (v2err.detail.empty() ? "" : "（" + v2err.detail + "）"),
                              v2err.code, v2err.detail);
            throw v2err;
        }
        try {
            Json b = {{"app_name", "trimemedia-web"}, {"username", user}, {"password", pass}};
            token = grab(callOnce("/v/api/v1/login", "POST", &b, {}, ""));
        } catch (const FnError& e) {
            if (e.kind == FnError::Server)
                throw FnError(FnError::Auth, "账号或密码错误" + (e.detail.empty() ? "" : "（" + e.detail + "）"), e.code,
                              e.detail);
            if (e.kind == FnError::Version) throw;
            throw;
        }
        if (token.empty()) throw FnError(FnError::Server, "登录成功但未返回 token");
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        token_ = token;
        user_ = user;
        pass_ = pass;
    }
    if (onTokenChanged) onTokenChanged(token);
    return token;
}

std::string FnClient::login(const std::string& server, const std::string& user, const std::string& pass) {
    std::lock_guard<std::mutex> rl(reloginMu_);
    clearSession();
    return doLogin(server, user, pass);
}

// ------------------------------------------------------------------ endpoints
static const Json& listOf(const Json& data) {
    static const Json empty = Json::array();
    if (data.is_array()) return data;
    if (data.is_object() && data.contains("list") && data["list"].is_array()) return data["list"];
    return empty;
}

Json FnClient::sysConfig() { return call("/v/api/v1/sys/config"); }
Json FnClient::sysVersion() { return call("/v/api/v1/sys/version"); }
Json FnClient::userInfo() { return call("/v/api/v1/user/info"); }

std::vector<Library> FnClient::libraries() {
    Json d = call("/v/api/v1/mediadb/list");
    std::vector<Library> v;
    for (auto& o : listOf(d)) v.push_back(Library::from(o));
    return v;
}

ItemPage FnClient::items(const ItemQuery& q) {
    Json b = Json::object();
    if (!q.parentGuid.empty()) {
        b["parent_guid"] = q.parentGuid;
        b["exclude_grouped_video"] = 0;
        b["sort_column"] = "sort_title";
        b["sort_type"] = "ASC";
    } else {
        if (!q.ancestorGuid.empty()) b["ancestor_guid"] = q.ancestorGuid;
        b["exclude_grouped_video"] = 1;
        b["sort_column"] = q.sortColumn;
        b["sort_type"] = q.sortType;
    }
    b["page"] = q.page;
    b["page_size"] = q.pageSize;
    if (!q.types.empty()) b["tags"] = {{"type", q.types}};
    Json d = call("/v/api/v1/item/list", "POST", &b);
    ItemPage p;
    p.total = d.is_object() ? jInt(d, {"total"}) : 0;
    for (auto& o : listOf(d)) p.items.push_back(MediaItem::from(o));
    if (p.total == 0) p.total = (int)p.items.size();
    return p;
}

MediaItem FnClient::itemDetail(const std::string& guid) {
    Json d = call("/v/api/v1/item/" + guid);
    if (!d.is_object()) throw FnError(FnError::Parse, "服务器返回的条目数据格式无法识别");
    return MediaItem::from(d);
}

std::vector<Season> FnClient::seasons(const std::string& g) {
    std::vector<Season> v;
    Json d = call("/v/api/v1/season/list/" + g);
    for (auto& o : listOf(d)) v.push_back(Season::from(o));
    return v;
}

std::vector<MediaItem> FnClient::episodes(const std::string& g) {
    std::vector<MediaItem> v;
    Json d = call("/v/api/v1/episode/list/" + g);
    for (auto& o : listOf(d)) v.push_back(MediaItem::from(o));
    return v;
}

std::vector<MediaItem> FnClient::playList() {
    std::vector<MediaItem> v;
    Json d = call("/v/api/v1/play/list");
    for (auto& o : listOf(d)) {
        MediaItem m = MediaItem::from(o);
        m.ts = jInt(o, {"ts", "watched_ts"});
        v.push_back(m);
    }
    return v;
}

std::vector<MediaItem> FnClient::search(const std::string& q) {
    std::vector<MediaItem> v;
    Json d = call("/v/api/v1/search/list", "GET", nullptr, {{"q", q}});
    for (auto& o : listOf(d)) v.push_back(MediaItem::from(o));
    return v;
}

std::vector<Person> FnClient::persons(const std::string& g, int pageSize) {
    Json b = {{"page", 1}, {"page_size", pageSize}};
    std::vector<Person> v;
    Json d = call("/v/api/v1/person/list/" + g, "POST", &b);
    for (auto& o : listOf(d)) v.push_back(Person::from(o));
    return v;
}

PlayInfo FnClient::playInfo(const std::string& itemGuid, const std::string& mediaGuid) {
    Json b = {{"item_guid", itemGuid}};
    if (!mediaGuid.empty()) b["media_guid"] = mediaGuid;
    Json d = call("/v/api/v1/play/info", "POST", &b);
    PlayInfo p = PlayInfo::from(d);
    if (p.itemGuid.empty()) p.itemGuid = itemGuid;
    return p;
}

StreamInfo FnClient::stream(const std::string& mediaGuid) {
    Json b = {{"media_guid", mediaGuid},
              {"ip", md5Hex(username())},
              {"header", {{"User-Agent", Json::array({kUserAgent})}}},
              {"level", 1}};
    return StreamInfo::from(call("/v/api/v1/stream", "POST", &b), mediaGuid);
}

Json FnClient::streamList(const std::string& itemGuid) { return call("/v/api/v1/stream/list/" + itemGuid); }

bool FnClient::recordProgress(const PlayInfo& pi, int pos, int dur, const std::string& resolution, int bitrate) {
    if (token().empty() || pos <= 0 || dur <= 0) return false;
    Json b = {{"item_guid", pi.itemGuid},
              {"media_guid", pi.mediaGuid},
              {"video_guid", pi.videoGuid},
              {"audio_guid", pi.audioGuid},
              {"subtitle_guid", pi.subtitleGuid},
              {"play_link", hostOf(server())},
              {"resolution", resolution},
              {"bitrate", bitrate},
              {"ts", pos},
              {"duration", dur}};
    try {
        call("/v/api/v1/play/record", "POST", &b);
        return true;
    } catch (const FnError& e) {
        if (e.kind == FnError::Expired) throw;
        return false;  // progress reporting is best effort
    }
}

void FnClient::markWatched(const std::string& itemGuid) {
    Json b = {{"item_guid", itemGuid}};
    call("/v/api/v1/item/watched", "POST", &b);
}

std::string FnClient::transcodeUrl(const StreamInfo& si, const Quality& q, const std::string& audioGuid,
                                   const std::string& subtitleGuid, int startSec) {
    // Encoder rule from the web player: the target is h264 or hevc, never the source codec.
    std::string c = si.videoCodec;
    for (auto& ch : c) ch = (char)tolower((unsigned char)ch);
    bool hevcSrc = c == "hevc" || c == "av1" || c == "vp8" || c == "vp9";
    Json b = {{"media_guid", si.mediaGuid},
              {"video_guid", si.videoGuid},
              {"video_encoder", hevcSrc ? "hevc" : "h264"},
              {"resolution", q.resolution},
              {"bitrate", q.bitrate},
              {"startTimestamp", startSec},
              {"audio_encoder", "aac"},
              {"audio_guid", audioGuid},
              {"subtitle_guid", subtitleGuid},
              {"channels", 2},
              {"forced_sdr", 0}};
    Json d = call("/v/api/v1/play/play", "POST", &b);
    std::string link = d.is_object() ? jStr(d, {"play_link"}) : "";
    if (link.empty()) throw FnError(FnError::Server, "服务器没有返回转码播放地址");
    if (link.rfind("http", 0) == 0) return link;
    return baseUrl() + (link[0] == '/' ? "" : "/") + link;
}

std::string FnClient::subtitleUrl(const std::string& g) const { return baseUrl() + "/v/api/v1/subtitle/dl/" + g; }

// ------------------------------------------------------------------ URLs
std::string FnClient::streamUrl(const std::string& mediaGuid) const {
    return baseUrl() + "/v/api/v1/media/range/" + mediaGuid;
}

std::string FnClient::imageUrl(const std::string& path, int width) const {
    if (path.empty()) return "";
    if (path.rfind("http", 0) == 0) return path;
    std::string p = path[0] == '/' ? path : "/" + path;
    return baseUrl() + "/v/api/v1/sys/img" + p + "?w=" + std::to_string(width);
}

Headers FnClient::authHeaders() const {
    std::string tok = token();
    return {{"Authorization", tok}, {"Cookie", cookieHeader(baseUrl(), tok)}, {"User-Agent", kUserAgent}};
}

PlaySource FnClient::playSource(const std::string& mediaGuid) const {
    PlaySource s;
    s.url = streamUrl(mediaGuid);
    s.headers = authHeaders();
    s.userAgent = kUserAgent;
    for (auto& h : s.headers)
        if (h.first == "Cookie") s.cookie = h.second;
    return s;
}

}  // namespace fn
