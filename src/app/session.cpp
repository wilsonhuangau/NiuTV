#include "app/session.hpp"

#include <borealis.hpp>

#include "app/activities.hpp"
#include "core/config.hpp"

namespace app {

static Args g_args;
Args& args() { return g_args; }

fn::FnClient& client() {
    static fn::FnClient c;
    return c;
}

void initSession() {
    fn::Settings s = fn::Config::instance().get();
    auto& c = client();
    c.setServer(s.server);
    c.setToken(s.token);
    c.setCredentials(s.username, s.password);
    c.onTokenChanged = [](const std::string& t) {
        fn::Config::instance().update([&](fn::Settings& st) { st.token = t; });
    };
    c.onSessionExpired = [] {
        // Re-login failed (password changed / server reset): back to the login page.
        brls::sync([] {
            fn::Config::instance().update([](fn::Settings& st) { st.token.clear(); });
            client().clearSession();
            showLogin(true);
        });
    };
}

bool hasSavedLogin() {
    fn::Settings s = fn::Config::instance().get();
    return !s.server.empty() && !s.token.empty();
}

void logout() {
    fn::Config::instance().clearLogin();
    client().clearSession();
    client().forgetCredentials();
    showLogin(false);
}

static bool g_loginShowing = false;

void showLogin(bool expired) {
    if (g_loginShowing) return;
    g_loginShowing = true;
    brls::Application::pushActivity(new LoginActivity(expired));
}

void loginClosed() { g_loginShowing = false; }

void showMain(int tab) { brls::Application::pushActivity(new MainActivity(tab)); }

std::string errorText(const std::string& what) { return "加载失败：" + what; }

}  // namespace app
