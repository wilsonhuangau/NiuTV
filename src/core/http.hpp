#pragma once
#include <atomic>
#include <string>
#include <utility>
#include <vector>

namespace fn {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::string body;
    Headers headers;
    long connectTimeoutSec = 8;
    long timeoutSec = 30;           // whole transfer
    size_t maxBytes = 0;            // 0 = unlimited; otherwise the body is truncated (not an error)
    bool followRedirects = false;   // the API client follows redirects itself so it can re-sign
    int retries = 0;                // extra attempts after a connect / timeout failure
    const std::atomic<bool>* cancel = nullptr;  // set to true to abort
};

struct HttpResponse {
    long status = 0;
    Headers headers;                    // names lower-cased
    std::vector<std::string> setCookies;
    std::string body;
    int curlCode = 0;                   // 0 = transport ok
    std::string error;                  // curl error text
    bool timedOut = false;
    bool cancelled = false;

    bool transportOk() const { return curlCode == 0; }
    std::string header(const std::string& lowerName) const;
};

// Idempotent. Call once at startup (borealis does not init curl for us).
void httpGlobalInit();

// Blocking; thread-safe (each call has its own easy handle).
HttpResponse httpPerform(const HttpRequest& req);

// Quitting: aborts every transfer, refuses new ones and waits up to `timeoutMs` until no thread
// is inside curl (libnx closes the socket service right after main() returns; a thread still
// in poll() then crashes). Returns false if transfers were still running at the timeout.
bool httpShutdown(int timeoutMs);

}  // namespace fn
