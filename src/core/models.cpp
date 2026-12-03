#include "core/models.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace fn {

static std::string scalarToString(const Json& v) {
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    if (v.is_number_float()) {
        char b[48];
        snprintf(b, sizeof b, "%g", v.get<double>());
        return b;
    }
    if (v.is_boolean()) return v.get<bool>() ? "1" : "0";
    return "";
}

static std::string trimStr(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string jStr(const Json& o, std::initializer_list<const char*> keys) {
    if (!o.is_object()) return "";
    for (auto k : keys) {
        auto it = o.find(k);
        if (it == o.end() || it->is_null()) continue;
        std::string s = trimStr(scalarToString(*it));
        if (!s.empty() && s != "null") return s;
    }
    return "";
}

int jInt(const Json& o, std::initializer_list<const char*> keys) {
    if (!o.is_object()) return 0;
    for (auto k : keys) {
        auto it = o.find(k);
        if (it == o.end() || it->is_null()) continue;
        if (it->is_number()) return (int)it->get<double>();
        if (it->is_boolean()) return it->get<bool>() ? 1 : 0;
        if (it->is_string()) {
            const std::string s = trimStr(it->get<std::string>());
            char* end = nullptr;
            long v = strtol(s.c_str(), &end, 10);
            if (end != s.c_str()) return (int)v;
        }
    }
    return 0;
}

double jDbl(const Json& o, std::initializer_list<const char*> keys) {
    if (!o.is_object()) return 0;
    for (auto k : keys) {
        auto it = o.find(k);
        if (it == o.end() || it->is_null()) continue;
        if (it->is_number()) return it->get<double>();
        if (it->is_string()) {
            const std::string s = it->get<std::string>();
            char* end = nullptr;
            double v = strtod(s.c_str(), &end);
            if (end != s.c_str()) return v;
        }
    }
    return 0;
}

// posters/backdrops can be a string, an array of strings or an array of {path,width,height}.
std::string jImage(const Json& o, std::initializer_list<const char*> keys) {
    if (!o.is_object()) return "";
    for (auto k : keys) {
        auto it = o.find(k);
        if (it == o.end() || it->is_null()) continue;
        if (it->is_string()) {
            std::string s = it->get<std::string>();
            if (!trimStr(s).empty()) return s;
        } else if (it->is_array()) {
            std::string best;
            long long bestArea = -1;
            for (auto& e : *it) {
                if (e.is_string()) {
                    if (bestArea < 0 && !e.get<std::string>().empty()) { best = e.get<std::string>(); bestArea = 0; }
                } else if (e.is_object()) {
                    std::string p = jStr(e, {"path", "url"});
                    if (p.empty()) continue;
                    long long area = (long long)jInt(e, {"width"}) * jInt(e, {"height"});
                    if (area > bestArea) { best = p; bestArea = area; }
                }
            }
            if (!best.empty()) return best;
        }
    }
    return "";
}

Library Library::from(const Json& o) {
    Library l;
    l.guid = jStr(o, {"guid"});
    l.title = jStr(o, {"title", "name", "mdb_name"});
    if (l.title.empty()) l.title = "媒体库";
    l.category = jStr(o, {"category", "mdb_category"});
    l.poster = jImage(o, {"posters", "poster", "backdrops", "backdrop"});
    return l;
}

static std::string yearOf(const std::string& d) {
    if (d.size() >= 4 && isdigit((unsigned char)d[0]) && isdigit((unsigned char)d[1]) && isdigit((unsigned char)d[2]) &&
        isdigit((unsigned char)d[3]))
        return d.substr(0, 4);
    return "";
}

MediaItem MediaItem::from(const Json& o) {
    MediaItem m;
    m.guid = jStr(o, {"guid"});
    m.title = jStr(o, {"title", "name", "tv_title"});
    if (m.title.empty()) m.title = "未命名";
    m.tvTitle = jStr(o, {"tv_title"});
    m.parentTitle = jStr(o, {"parent_title"});
    m.type = jStr(o, {"type"});
    m.poster = jImage(o, {"poster", "posters", "still_path", "backdrop"});
    m.still = jImage(o, {"still_path", "backdrop", "backdrops"});
    m.overview = jStr(o, {"overview", "plot", "description"});
    m.rating = jDbl(o, {"vote_average", "rating"});
    m.releaseDate = jStr(o, {"release_date", "air_date", "premiere_date"});
    m.year = yearOf(m.releaseDate);
    m.seasonNumber = jInt(o, {"season_number", "seasonNumber"});
    m.episodeNumber = jInt(o, {"episode_number", "episodeNumber"});
    m.duration = jInt(o, {"duration"});
    m.ts = jInt(o, {"ts", "watched_ts"});
    m.watched = jInt(o, {"watched", "is_watched"}) >= 1 || (m.duration > 0 && m.ts > 0 && m.ts >= m.duration - 30);
    m.favorite = jInt(o, {"is_favorite"}) >= 1;
    int le = jInt(o, {"local_number_of_episodes"});
    m.episodes = le > 0 ? le : jInt(o, {"number_of_episodes"});
    int ls = jInt(o, {"local_number_of_seasons"});
    m.seasons = ls > 0 ? ls : jInt(o, {"number_of_seasons"});
    m.ancestorGuid = jStr(o, {"ancestor_guid"});
    m.parentGuid = jStr(o, {"parent_guid"});
    if (o.contains("genres") && o["genres"].is_array())
        for (auto& g : o["genres"]) {
            std::string s = g.is_object() ? jStr(g, {"name", "title"}) : scalarToString(g);
            if (!s.empty()) m.genres.push_back(s);
        }
    return m;
}

std::string MediaItem::subtitle() const {
    std::string s;
    auto add = [&](const std::string& p) {
        if (p.empty()) return;
        if (!s.empty()) s += " · ";
        s += p;
    };
    if (seasonNumber > 0 || episodeNumber > 0) {
        std::string p;
        if (seasonNumber > 0) p += "S" + std::to_string(seasonNumber);
        if (episodeNumber > 0) p += "E" + std::to_string(episodeNumber);
        add(p);
    }
    if (episodes > 0 && type == "TV") add(std::to_string(episodes) + " 集");
    else if (seasons > 1 && type == "TV") add(std::to_string(seasons) + " 季");
    add(year);
    return s;
}

Season Season::from(const Json& o) {
    Season s;
    s.guid = jStr(o, {"guid"});
    s.number = jInt(o, {"season_number", "seasonNumber"});
    s.title = jStr(o, {"title", "name"});
    if (s.title.empty()) s.title = "第 " + std::to_string(s.number) + " 季";
    s.poster = jImage(o, {"poster", "posters"});
    int le = jInt(o, {"local_number_of_episodes"});
    s.episodes = le > 0 ? le : jInt(o, {"episode_number", "number_of_episodes"});
    return s;
}

Person Person::from(const Json& o) {
    Person p;
    p.guid = jStr(o, {"person_guid", "guid"});
    p.name = jStr(o, {"name", "original_name"});
    p.job = jStr(o, {"job"});
    p.role = jStr(o, {"role", "character"});
    p.profile = jImage(o, {"profile_path"});
    return p;
}

PlayInfo PlayInfo::from(const Json& o) {
    PlayInfo p;
    p.itemGuid = jStr(o, {"guid"});
    p.mediaGuid = jStr(o, {"media_guid"});
    p.videoGuid = jStr(o, {"video_guid"});
    p.audioGuid = jStr(o, {"audio_guid"});
    p.subtitleGuid = jStr(o, {"subtitle_guid"});
    p.type = jStr(o, {"type"});
    p.parentGuid = jStr(o, {"parent_guid"});
    Json item = o.contains("item") && o["item"].is_object() ? o["item"] : Json::object();
    p.item = MediaItem::from(item);
    if (p.item.guid.empty()) p.item.guid = p.itemGuid;
    p.ts = jInt(item, {"ts"});
    if (p.ts <= 0) p.ts = jInt(o, {"ts"});
    return p;
}

std::string langName(const std::string& l) {
    if (l == "chi" || l == "zho" || l == "zh" || l == "chs" || l == "cht") return "中文";
    if (l == "eng" || l == "en") return "英语";
    if (l == "jpn" || l == "ja") return "日语";
    if (l == "kor" || l == "ko") return "韩语";
    if (l == "fre" || l == "fra" || l == "fr") return "法语";
    if (l == "ger" || l == "deu" || l == "de") return "德语";
    if (l == "und" || l.empty()) return "未知";
    return l;
}

std::string channelLayout(int ch) {
    switch (ch) {
        case 1: return "1.0";
        case 2: return "2.0";
        case 6: return "5.1";
        case 8: return "7.1";
        default: return ch > 0 ? std::to_string(ch) + "ch" : "";
    }
}

std::string Track::label() const {
    std::string s = langName(language);
    if (!title.empty()) s += " " + title;
    std::string c = codec;
    std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch) { return (char)toupper(ch); });
    std::string tail = c;
    std::string lay = channelLayout(channels);
    if (!lay.empty()) tail += (tail.empty() ? "" : " ") + lay;
    if (!tail.empty()) s += " · " + tail;
    return s;
}

std::string Track::labelSub() const {
    std::string s = langName(language);
    if (!title.empty()) s += " " + title;
    return s + (external ? "（外挂）" : "（内封）");
}

std::string Quality::label() const {
    if (resolution.empty() || resolution == "原画") return "原画";
    std::string r = resolution;
    if (r == "4k" || r == "4K") r = "4K";
    else if (isdigit((unsigned char)r[0])) r += "P";
    if (bitrate > 0) {
        char b[32];
        snprintf(b, sizeof b, " %.1fMbps", bitrate / 1e6);
        r += b;
    }
    return r;
}

static Track trackFrom(const Json& o) {
    Track t;
    t.index = jInt(o, {"index"});
    t.guid = jStr(o, {"guid"});
    t.title = jStr(o, {"title"});
    t.language = jStr(o, {"language"});
    t.codec = jStr(o, {"codec_name"});
    t.channels = jInt(o, {"channels"});
    t.external = jInt(o, {"is_external"}) == 1;
    return t;
}

static Quality qualityFrom(const Json& o) {
    Quality q;
    q.bitrate = jInt(o, {"bitrate"});
    q.resolution = jStr(o, {"resolution"});
    q.url = jStr(o, {"url"});
    q.progressive = jInt(o, {"progressive"}) != 0;
    q.isM3u8 = jInt(o, {"is_m3u8"}) != 0;
    return q;
}

StreamInfo StreamInfo::from(const Json& o, const std::string& mediaGuid) {
    StreamInfo s;
    s.raw = o;
    s.mediaGuid = mediaGuid;
    if (o.contains("file_stream") && o["file_stream"].is_object()) {
        auto& f = o["file_stream"];
        s.fileName = jStr(f, {"file_name"});
        s.size = (long long)jDbl(f, {"size"});
    }
    if (o.contains("video_stream") && o["video_stream"].is_object()) {
        auto& v = o["video_stream"];
        s.videoCodec = jStr(v, {"codec_name"});
        s.width = jInt(v, {"width"});
        s.height = jInt(v, {"height"});
        s.videoGuid = jStr(v, {"guid"});
        s.resolutionType = jStr(v, {"resolution_type"});
        s.colorRange = jStr(v, {"color_range_type"});
        s.videoProfile = jStr(v, {"profile"});
        s.bps = jInt(v, {"bps", "bit_rate"});
    }
    if (o.contains("audio_streams") && o["audio_streams"].is_array())
        for (auto& a : o["audio_streams"]) s.audio.push_back(trackFrom(a));
    if (o.contains("subtitle_streams") && o["subtitle_streams"].is_array())
        for (auto& a : o["subtitle_streams"]) s.subtitles.push_back(trackFrom(a));
    if (o.contains("qualities") && o["qualities"].is_array())
        for (auto& q : o["qualities"]) s.qualities.push_back(qualityFrom(q));
    if (o.contains("direct_link_qualities") && o["direct_link_qualities"].is_array())
        for (auto& q : o["direct_link_qualities"]) s.directLinks.push_back(qualityFrom(q));
    return s;
}

}  // namespace fn
