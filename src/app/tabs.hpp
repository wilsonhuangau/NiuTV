#pragma once
#include <borealis.hpp>
#include <string>

namespace app {
brls::View* createHomeTab();
brls::View* createLibraryTab();
brls::View* createSearchTab();
brls::View* createMineTab();
brls::View* createSettingsTab();
std::string FnClient_hostLabel();  // "192.168.1.5:5666"
}  // namespace app
