#pragma once
#include <string>

namespace fn {
const char* appVersion();      // "0.1.0"
std::string versionLabel();    // "v0.1.0 · 11-25 21:30" (build time)
}  // namespace fn
