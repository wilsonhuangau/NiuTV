#pragma once
// fnOS 飞牛影视 API client. Protocol reference: FnTvbox FnApi.kt (see DESIGN.md §2).
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/http.hpp"
#include "core/models.hpp"

namespace fn {

// All errors thrown by the client carry a Chinese message that can be shown as is.
class FnError : public std::runtime_error {
public:
    enum Kind { Network, Timeout, Auth, Expired, Server, Version, Parse, Cancelled };
    FnError(Kind k, const std::string& msg, int apiCode = 0, const std::string& detail = "")
        : std::runtime_error(msg), kind(k), code(apiCode), detail(detail) {}
    Kind kind;
    int code;            // API "code" when the server answered
    std::string detail;  // server message / transport error text, for logs
};

constexpr const char* kUserAgent = "Mozilla/5.0 (Linux; Android 12; Android TV) FnTV/1.0";

class FnClient {
public:
    FnClient() = default;

    // ---- pure helpers (public so tests can poke at them)
    static std::string normalizeServer(const std::string& input);
    static std::string hostOf(const std::string& server);
    static std::string rand6();
    // sign = md5("<KEY>_<path>_<nonce>_<ts>_<md5(signData)>_<SECRET>")
    static std::string makeAuthx(const std::string& path, const std::string& signData, const std::string& nonce = "",
                                 long long tsMs = 0);
    // Body with "nonce" appended last, exactly the bytes that are signed and sent.
    static std::string bodyWithNonce(const Json& body, const std::string& nonce);

    // ---- session
    void setServer(const std::string& server);
    void setToken(const std::string& token);
    void setCredentials(const std::string& user, const std::string& pass);
    std::string server() const;
    std::string baseUrl() const;  // effective base (after redirects)
    std::string token() const;
    std::string username() const;
    bool loggedIn() const { return !token().empty(); }
    void clearSession();  // forget token + cookies (credentials kept)
    void forgetCredentials();

    // Called after every successful (re)login and when the session is lost for good.
    std::function<void(const std::string& token)> onTokenChanged;
    std::function<void()> onSessionExpired;

    // Logs in with SHA-256 password on v2, falls back to the v1 plain-text endpoint. Saves token +
    // credentials (for auto re-login). Throws FnError.
    std::string login(const std::string& server, const std::string& user, const std::string& pass);

    // ---- endpoints
    Json sysConfig();
    Json sysVersion();
    Json userInfo();
    std::vector<Library> libraries();
    ItemPage items(const ItemQuery& q);
    MediaItem itemDetail(const std::string& guid);
    std::vector<Season> seasons(const std::string& seriesGuid);
    std::vector<MediaItem> episodes(const std::string& seasonGuid);
    std::vector<MediaItem> playList();  // continue watching
    std::vector<MediaItem> search(const std::string& q);
    std::vector<Person> persons(const std::string& itemGuid, int pageSize = 200);
    PlayInfo playInfo(const std::string& itemGuid, const std::string& mediaGuid = "");
    StreamInfo stream(const std::string& mediaGuid);
    Json streamList(const std::string& itemGuid);
    // Best effort: false when position/duration are not positive or the call failed (session loss throws).
    bool recordProgress(const PlayInfo& pi, int positionSec, int durationSec, const std::string& resolution = "原画",
                        int bitrate = 0);
    void markWatched(const std::string& itemGuid);
    // Server-side transcode (what the web player does): POST play/play -> play_link (an HLS playlist on the
    // NAS). Returns the absolute URL; use playSource-style headers (authHeaders()) to open it.
    std::string transcodeUrl(const StreamInfo& si, const Quality& q, const std::string& audioGuid,
                             const std::string& subtitleGuid, int startSec);
    std::string subtitleUrl(const std::string& subtitleGuid) const;  // external subtitle file

    // ---- URLs + media access
    std::string streamUrl(const std::string& mediaGuid) const;  // original file: /v/api/v1/media/range/<guid>
    std::string imageUrl(const std::string& path, int width = 500) const;
    Headers authHeaders() const;  // Authorization + Cookie + User-Agent (media/images need no Authx)
    PlaySource playSource(const std::string& mediaGuid) const;
    // Authenticated GET of an arbitrary URL on the server (images, ranges). Re-logs in on 401.
    HttpResponse fetch(const std::string& url, size_t maxBytes = 0, const std::atomic<bool>* cancel = nullptr);

    // Low level: returns the "data" member (may be array / object / null).
    Json call(const std::string& path, const std::string& method = "GET", const Json* body = nullptr,
              const std::vector<std::pair<std::string, std::string>>& query = {});

private:
    Json callOnce(const std::string& path, const std::string& method, const Json* body,
                  const std::vector<std::pair<std::string, std::string>>& query, const std::string& token);
    std::string doLogin(const std::string& server, const std::string& user, const std::string& pass);
    bool relogin(const std::string& failedToken);
    void captureCookies(const std::string& url, const std::vector<std::string>& setCookies);
    std::string cookieHeader(const std::string& url, const std::string& token) const;

    mutable std::mutex mu_;
    std::string server_, base_, token_, user_, pass_;
    mutable std::mutex cookieMu_;
    std::map<std::string, std::map<std::string, std::string>> cookies_;
    std::mutex reloginMu_;
};

}  // namespace fn
