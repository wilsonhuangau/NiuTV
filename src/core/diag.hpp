#pragma once
// "连接诊断": runs the real client flow against the logged-in server, step by step, so problems on a real
// fnOS can be reported from the Switch (result is also written to the log).
#include <functional>
#include <string>
#include <vector>

#include "core/fnapi.hpp"

namespace fn {

struct DiagStep {
    std::string name;
    bool ok = false;
    bool skipped = false;
    std::string message;
    int ms = 0;
};

std::vector<DiagStep> runDiagnostics(FnClient& c, const std::function<void(const DiagStep&)>& onStep);
std::string diagSummary(const std::vector<DiagStep>& steps);  // "10 项通过，1 项失败，1 项跳过"

}  // namespace fn
