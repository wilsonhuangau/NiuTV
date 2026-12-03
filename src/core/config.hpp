#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "core/models.hpp"

namespace fn {

// $NIUTV_HOME, else sdmc:/switch/NiuTV on Switch, ux0:data/NiuTV on PS Vita, else ~/.niutv.
std::string dataDir();
std::string dataPath(const std::string& rel);
bool makeDirs(const std::string& path);
bool readFile(const std::string& path, std::string& out);
bool writeFileAtomic(const std::string& path, const std::string& data);

struct Settings {
    std::string server, username, password, token;
    std::string quality = "原画";  // "原画" or a transcode resolution label
    bool hwdec = true;
    bool autoNext = true;
    bool seekPreview = true;
    bool verboseLog = false;  // log every API response body
    int lastLibrary = 0;
    std::vector<std::string> searchHistory;  // newest first
};

class Config {
public:
    static Config& instance();
    void load();  // config.json in dataDir(); missing / broken file -> defaults
    bool save();
    Settings get() const;
    void update(const std::function<void(Settings&)>& fn);  // mutate + save
    void clearLogin();                                         // log out: drop token and password

private:
    mutable std::mutex mu_;
    Settings s_;
};

}  // namespace fn
