#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "core/http.hpp"
#include "nlohmann/json.hpp"

namespace fn {

using Json = nlohmann::json;

// Tolerant readers: the API mixes snake_case / camelCase and numbers as strings.
std::string jStr(const Json& o, std::initializer_list<const char*> keys);
int jInt(const Json& o, std::initializer_list<const char*> keys);
double jDbl(const Json& o, std::initializer_list<const char*> keys);
std::string jImage(const Json& o, std::initializer_list<const char*> keys);

std::string langName(const std::string& iso);       // chi -> 中文
std::string channelLayout(int channels);            // 6 -> 5.1

struct Library {
    std::string guid, title, category, poster;
    static Library from(const Json& o);
};

struct MediaItem {
    std::string guid, title, tvTitle, type, poster, still, overview, year, releaseDate;
    std::string ancestorGuid, parentGuid, parentTitle;
    double rating = 0;
    int seasonNumber = 0, episodeNumber = 0;
    bool watched = false, favorite = false;
    int ts = 0, duration = 0;       // seconds
    int episodes = 0, seasons = 0;  // local counts
    std::vector<std::string> genres;

    float progress() const { return (duration > 0 && ts > 0) ? std::min(1.0f, (float)ts / duration) : 0.0f; }
    bool isSeries() const { return type == "TV"; }
    bool isFolder() const { return type == "Directory" || type == "Folder"; }
    // "S1E5 · 12 集 · 2024"
    std::string subtitle() const;
    static MediaItem from(const Json& o);
};

struct ItemPage {
    int total = 0;
    std::vector<MediaItem> items;
};

struct ItemQuery {
    std::string ancestorGuid, parentGuid;
    int page = 1, pageSize = 60;
    std::string sortColumn = "create_time";  // create_time / sort_title / vote_average / release_date
    std::string sortType = "DESC";
    std::vector<std::string> types = {"Movie", "TV", "Directory", "Video", "LiveChannel"};
};

struct Season {
    std::string guid, title, poster;
    int number = 0, episodes = 0;
    static Season from(const Json& o);
};

struct Person {
    std::string guid, name, job, profile, role;
    static Person from(const Json& o);
};

struct PlayInfo {
    std::string itemGuid, parentGuid, mediaGuid, videoGuid, audioGuid, subtitleGuid, type;
    int ts = 0;  // resume position, seconds
    MediaItem item;
    static PlayInfo from(const Json& o);
};

struct Track {
    int index = 0;
    std::string guid, title, language, codec;
    int channels = 0;
    bool external = false;  // subtitle file next to the video (download via /subtitle/dl/<guid>)
    std::string label() const;     // audio: "中文 · AAC 2.0"
    std::string labelSub() const;  // subtitle: "中文（内封）" / "英语（外挂）"
};

struct Quality {
    int bitrate = 0;
    std::string resolution, url;
    bool progressive = false, isM3u8 = false;
    std::string label() const;  // "1080P 5.0Mbps" / "原画"
};

struct StreamInfo {
    std::string mediaGuid, fileName, videoCodec, videoGuid, resolutionType, colorRange, videoProfile;
    int bps = 0;
    long long size = 0;
    int width = 0, height = 0;
    std::vector<Track> audio, subtitles;
    std::vector<Quality> qualities, directLinks;
    Json raw;
    static StreamInfo from(const Json& o, const std::string& mediaGuid);
};

// What mpv needs to open the original file.
struct PlaySource {
    std::string url;
    Headers headers;      // Authorization / Cookie / User-Agent
    std::string userAgent;
    std::string cookie;
};

}  // namespace fn
