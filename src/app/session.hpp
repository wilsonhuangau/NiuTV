#pragma once
#include <string>

#include "core/fnapi.hpp"

namespace app {

// Command line / debug options (desktop testing).
struct Args {
    std::string server, user, pass, page, query;
};
Args& args();

fn::FnClient& client();
// Wires the client to the saved config (token persistence, session-expired -> login page).
void initSession();
bool hasSavedLogin();
void logout();  // drops token + password, shows the login page

// Entry points. `expired` = login shown on top of the running app (pops itself on success).
void showLogin(bool expired = false);
void showMain(int tab = 0);
void loginClosed();  // called by the login activity when it goes away
std::string errorText(const std::string& what);  // "加载失败：…"

}  // namespace app
