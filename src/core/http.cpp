#include "core/http.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <mutex>
#include <thread>

namespace fn {

std::string HttpResponse::header(const std::string& lowerName) const {
    for (auto& h : headers)
        if (h.first == lowerName) return h.second;
    return "";
}

void httpGlobalInit() {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

namespace {

std::atomic<bool> g_quitting{false};  // httpShutdown(): abort everything, start nothing new
std::atomic<int> g_inflight{0};       // threads inside curl_easy_perform

struct Ctx {
    HttpResponse* resp;
    size_t maxBytes;
    const std::atomic<bool>* cancel;
    bool truncated = false;
};

size_t writeCb(char* p, size_t sz, size_t n, void* ud) {
    auto* c = (Ctx*)ud;
    size_t len = sz * n;
    if (c->maxBytes && c->resp->body.size() + len > c->maxBytes) {
        size_t room = c->maxBytes - c->resp->body.size();
        c->resp->body.append(p, room);
        c->truncated = true;
        return 0;  // abort transfer; reported as CURLE_WRITE_ERROR, which we treat as success
    }
    c->resp->body.append(p, len);
    return len;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') i++;
    return s.substr(i);
}

size_t headerCb(char* p, size_t sz, size_t n, void* ud) {
    auto* c = (Ctx*)ud;
    size_t len = sz * n;
    std::string line(p, len);
    if (line.rfind("HTTP/", 0) == 0) {  // new response (redirect / 100-continue): reset
        c->resp->headers.clear();
        c->resp->setCookies.clear();
        return len;
    }
    auto colon = line.find(':');
    if (colon == std::string::npos) return len;
    std::string name = line.substr(0, colon);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
    std::string value = trim(line.substr(colon + 1));
    if (name == "set-cookie") c->resp->setCookies.push_back(value);
    c->resp->headers.emplace_back(name, value);
    return len;
}

int progressCb(void* ud, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* c = (Ctx*)ud;
    return (g_quitting.load() || (c->cancel && c->cancel->load())) ? 1 : 0;
}

HttpResponse once(const HttpRequest& req) {
    HttpResponse resp;
    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.curlCode = CURLE_FAILED_INIT;
        resp.error = "curl init failed";
        return resp;
    }
    Ctx ctx{&resp, req.maxBytes, req.cancel};
    curl_easy_setopt(curl, CURLOPT_URL, req.url.c_str());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req.method.c_str());
    if (req.method == "HEAD") curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    if (!req.body.empty() || req.method == "POST" || req.method == "PUT" || req.method == "PATCH") {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, req.body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)req.body.size());
    }
    curl_slist* hl = nullptr;
    for (auto& h : req.headers) hl = curl_slist_append(hl, (h.first + ": " + h.second).c_str());
    hl = curl_slist_append(hl, "Expect:");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hl);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, req.connectTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, req.timeoutSec);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, req.followRedirects ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);  // NAS certificates are self-signed
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    g_inflight++;
    CURLcode rc = g_quitting.load() ? CURLE_ABORTED_BY_CALLBACK : curl_easy_perform(curl);
    g_inflight--;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.status);
    if (rc == CURLE_WRITE_ERROR && ctx.truncated) rc = CURLE_OK;
    resp.curlCode = (int)rc;
    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
        resp.timedOut = rc == CURLE_OPERATION_TIMEDOUT;
        resp.cancelled = rc == CURLE_ABORTED_BY_CALLBACK;
    }
    curl_slist_free_all(hl);
    curl_easy_cleanup(curl);
    return resp;
}

}  // namespace

bool httpShutdown(int timeoutMs) {
    g_quitting = true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (g_inflight.load() > 0) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    curl_global_cleanup();
    return true;
}

HttpResponse httpPerform(const HttpRequest& req) {
    httpGlobalInit();
    HttpResponse resp = once(req);
    for (int i = 0; i < req.retries && !resp.transportOk() && !resp.cancelled; i++) resp = once(req);
    return resp;
}

}  // namespace fn
