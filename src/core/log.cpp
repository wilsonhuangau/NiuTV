#include "core/log.hpp"

#include <sys/stat.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "core/config.hpp"
#include "core/io_gate.hpp"

namespace fn {
namespace log {

static std::mutex g_mu;
static FILE* g_file = nullptr;
static std::atomic<bool> g_verbose{false};
static constexpr long kMaxBytes = 1 << 20;

std::string path() { return dataPath("niutv.log"); }

void setVerbose(bool on) { g_verbose = on; }
bool verbose() { return g_verbose; }

std::string clip(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    return s.substr(0, n) + "...(truncated, " + std::to_string(s.size()) + " bytes)";
}

static void openFile() {
    makeDirs(dataDir());
    g_file = fopen(path().c_str(), "a");
}

void write(const char* level, const std::string& msg) {
    iogate::Op io;  // after shutdown: the SD card is about to be unmounted, drop the line
    if (!io) return;
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_file) openFile();
    if (!g_file) return;
    if (ftell(g_file) > kMaxBytes) {
        fclose(g_file);
        g_file = nullptr;
        std::string old = path() + ".1";
        std::remove(old.c_str());
        std::rename(path().c_str(), old.c_str());
        openFile();
        if (!g_file) return;
    }
    auto now = std::chrono::system_clock::now();
    time_t t = std::chrono::system_clock::to_time_t(now);
    int ms = (int)(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char ts[40];
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tmv);
    fprintf(g_file, "%s.%03d %-5s %s\n", ts, ms, level, msg.c_str());
    fflush(g_file);
}

}  // namespace log
}  // namespace fn
