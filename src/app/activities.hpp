#pragma once
#include <borealis.hpp>
#include <memory>
#include <string>
#include <vector>

#include "core/models.hpp"
#include "core/threads.hpp"

namespace app {

class LoginActivity : public brls::Activity {
public:
    explicit LoginActivity(bool expired) : expired(expired) {}
    ~LoginActivity() override;
    brls::View* createContentView() override;

private:
    void doLogin();
    bool expired;
    std::string server, user, pass;
    brls::Label* status = nullptr;
    brls::Box* button = nullptr;
    bool busy = false;
    fn::Alive alive = fn::makeAlive();
};

class MainActivity : public brls::Activity {
public:
    explicit MainActivity(int tab = 0) : tab(tab) {}
    brls::View* createContentView() override;
    static void gotoLibrary(const std::string& libGuid);  // 首页「更多」
    static std::string pendingLibrary;

private:
    int tab;
};

void openDiagnostics();  // 设置 → 连接诊断

// Opens the detail page (movie or series).
void openDetail(const fn::MediaItem& item);
void openDetailGuid(const std::string& guid);

struct PlayRequest {
    std::string itemGuid;
    std::vector<fn::MediaItem> playlist;  // episodes of the season (empty for movies)
    int index = -1;
    int startSec = -1;  // -1 = server resume position
};
void openPlayer(const PlayRequest& req);

}  // namespace app
