#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/ui.hpp"
#include "app/version.hpp"
#include "core/config.hpp"

using namespace brls;

namespace app {

LoginActivity::~LoginActivity() {
    alive->store(false);
    loginClosed();
}

View* LoginActivity::createContentView() {
    fn::Settings s = fn::Config::instance().get();
    Args& a = args();
    server = !a.server.empty() ? a.server : s.server;
    user = !a.user.empty() ? a.user : s.username;
    pass = !a.pass.empty() ? a.pass : s.password;

    auto* root = new Box(Axis::COLUMN);
    root->setJustifyContent(JustifyContent::CENTER);
    root->setAlignItems(AlignItems::CENTER);
    root->setBackgroundColor(nvgRGB(0x14, 0x17, 0x1C));

    auto* card = new Box(Axis::COLUMN);
    card->setWidth(560);
    card->setPadding(28, 32, 28, 32);
    card->setCornerRadius(14);
    card->setBackgroundColor(nvgRGBA(255, 255, 255, 12));
    card->setAlignItems(AlignItems::STRETCH);

    auto* title = ui::label("牛影", 44, ui::accent());
    title->setHorizontalAlign(HorizontalAlign::CENTER);
    card->addView(title);
    auto* sub = ui::label(expired ? "登录已过期，请重新登录" : "登录到你的 fnOS 服务器", 18,
                          expired ? nvgRGB(0xFF, 0xC8, 0x3D) : ui::textDim());
    sub->setHorizontalAlign(HorizontalAlign::CENTER);
    sub->setMarginTop(10);
    sub->setMarginBottom(18);
    card->addView(sub);

    auto* serverCell = new InputCell();
    serverCell->init("服务器地址", server, [this](std::string t) { server = t; }, "192.168.1.100:5666",
                     "服务器地址，例如 192.168.1.100:5666", 80);
    card->addView(serverCell);
    auto* userCell = new InputCell();
    userCell->init("用户名", user, [this](std::string t) { user = t; }, "", "用户名", 48);
    card->addView(userCell);
    auto* passCell = new DetailCell();
    passCell->setText("密码");
    passCell->setDetailText(pass.empty() ? "点击输入" : std::string(std::min<size_t>(pass.size(), 12), '*'));
    passCell->registerClickAction([this, passCell](View*) {
        ui::openKeyboard("密码", "", [this, passCell](std::string t) {
            pass = t;
            passCell->setDetailText(t.empty() ? "点击输入" : std::string(std::min<size_t>(t.size(), 12), '*'));
        }, 64, true);  // masked on the Switch keyboard
        return true;
    });
    card->addView(passCell);

    button = ui::accentButton("登录", 0, 52, [this] { doLogin(); });
    button->setMarginTop(22);
    card->addView(button);

    status = ui::label(" ", 18, nvgRGB(0xFF, 0x7A, 0x7A));
    status->setMarginTop(14);
    status->setIsWrapping(true);
    status->setHorizontalAlign(HorizontalAlign::CENTER);
    card->addView(status);

    root->addView(card);
    auto* ver = ui::label(fn::versionLabel(), 14, ui::textDim());
    ver->setMarginTop(16);
    root->addView(ver);
    return root;
}

void LoginActivity::doLogin() {
    if (busy) return;
    if (server.empty() || user.empty() || pass.empty()) {
        status->setTextColor(nvgRGB(0xFF, 0x7A, 0x7A));
        status->setText("请填写服务器地址、用户名和密码");
        return;
    }
    busy = true;
    status->setTextColor(ui::textDim());
    status->setText("登录中…");
    std::string srv = server, u = user, p = pass;
    fn::async<std::string>(
        [srv, u, p] {
            std::string tok = client().login(srv, u, p);
            client().libraries();  // make sure the account can actually browse
            return tok;
        },
        [this, srv, u, p](fn::Result<std::string> r) {
            busy = false;
            if (!r.ok) {
                status->setTextColor(nvgRGB(0xFF, 0x7A, 0x7A));
                status->setText(r.error);
                return;
            }
            fn::Config::instance().update([&](fn::Settings& s) {
                s.server = client().server();
                s.username = u;
                s.password = p;
                s.token = r.value;
            });
            if (expired) Application::popActivity(TransitionAnimation::FADE);
            else showMain(0);
        },
        alive);
}

}  // namespace app
