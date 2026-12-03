#include "app/activities.hpp"
#include "app/session.hpp"
#include "app/tabs.hpp"
#include "app/ui.hpp"
#include "app/version.hpp"
#include "core/config.hpp"

using namespace brls;

namespace app {

std::string MainActivity::pendingLibrary;
static TabFrame* g_tabs = nullptr;

void MainActivity::gotoLibrary(const std::string& libGuid) {
    pendingLibrary = libGuid;
    if (g_tabs) g_tabs->focusTab(1);
}

View* MainActivity::createContentView() {
    Application::getStyle().addMetric("brls/tab_frame/sidebar_width", 240.0f);
    auto* tabs = new TabFrame();
    g_tabs = tabs;
    tabs->addTab("首页", createHomeTab);
    tabs->addTab("媒体库", createLibraryTab);
    tabs->addTab("搜索", createSearchTab);
    tabs->addTab("我的", createMineTab);
    tabs->addSeparator();
    tabs->addTab("设置", createSettingsTab);
    auto* frame = new AppletFrame(tabs);
    std::string name = FnClient_hostLabel();
    frame->setTitle("牛影" + (name.empty() ? "" : "  ·  " + name));
    frame->setIcon(std::string(BRLS_RESOURCES) + "icon/niutv.jpg");
    if (tab > 0) tabs->focusTab(tab);
    return frame;
}

}  // namespace app
