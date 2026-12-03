#include "core/config.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <fstream>
#include <functional>
#include <sstream>

#include "core/io_gate.hpp"

namespace fn {

std::string dataDir() {
    if (const char* e = getenv("NIUTV_HOME")) {
        if (*e) return e;
    }
#ifdef __SWITCH__
    return "sdmc:/switch/NiuTV";
#elif defined(__PSV__)
    return "ux0:data/NiuTV";
#else
    const char* h = getenv("HOME");
    return std::string(h ? h : ".") + "/.niutv";
#endif
}

std::string dataPath(const std::string& rel) { return dataDir() + "/" + rel; }

bool makeDirs(const std::string& path) {
    iogate::Op io;
    if (!io) return false;
    std::string cur;
    for (size_t i = 0; i <= path.size(); i++) {
        if (i == path.size() || path[i] == '/') {
            if (!cur.empty() && cur != "sdmc:" && cur.back() != ':') {
                if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                    struct stat st;
                    if (stat(cur.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
                }
            }
        }
        if (i < path.size()) cur.push_back(path[i]);
    }
    return true;
}

bool readFile(const std::string& path, std::string& out) {
    iogate::Op io;
    if (!io) return false;
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool writeFileAtomic(const std::string& path, const std::string& data) {
    iogate::Op io;
    if (!io) return false;
    std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), (std::streamsize)data.size());
        if (!f) return false;
    }
    std::remove(path.c_str());  // rename over an existing file is not portable on FAT/libnx
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

Config& Config::instance() {
    static Config c;
    return c;
}

void Config::load() {
    std::lock_guard<std::mutex> l(mu_);
    s_ = Settings();
    std::string txt;
    if (!readFile(dataPath("config.json"), txt)) return;
    Json j = Json::parse(txt, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return;
    auto str = [&](const char* k, std::string& dst) {
        if (j.contains(k) && j[k].is_string()) dst = j[k].get<std::string>();
    };
    auto boolean = [&](const char* k, bool& dst) {
        if (j.contains(k) && j[k].is_boolean()) dst = j[k].get<bool>();
    };
    str("server", s_.server);
    str("username", s_.username);
    str("password", s_.password);
    str("token", s_.token);
    str("quality", s_.quality);
    boolean("hwdec", s_.hwdec);
    boolean("autoNext", s_.autoNext);
    boolean("seekPreview", s_.seekPreview);
    boolean("verboseLog", s_.verboseLog);
    if (j.contains("searchHistory") && j["searchHistory"].is_array())
        for (auto& e : j["searchHistory"])
            if (e.is_string()) s_.searchHistory.push_back(e.get<std::string>());
    if (j.contains("lastLibrary") && j["lastLibrary"].is_number()) s_.lastLibrary = j["lastLibrary"].get<int>();
}

bool Config::save() {
    Json j = {{"server", s_.server},   {"username", s_.username}, {"password", s_.password},
              {"token", s_.token},     {"quality", s_.quality},   {"hwdec", s_.hwdec},
              {"autoNext", s_.autoNext}, {"seekPreview", s_.seekPreview}, {"verboseLog", s_.verboseLog}, {"lastLibrary", s_.lastLibrary},
              {"searchHistory", s_.searchHistory}};
    makeDirs(dataDir());
    return writeFileAtomic(dataPath("config.json"), j.dump(2));
}

Settings Config::get() const {
    std::lock_guard<std::mutex> l(mu_);
    return s_;
}

void Config::update(const std::function<void(Settings&)>& fn) {
    std::lock_guard<std::mutex> l(mu_);
    fn(s_);
    save();
}

void Config::clearLogin() {
    update([](Settings& s) {
        s.token.clear();
        s.password.clear();
    });
}

}  // namespace fn
