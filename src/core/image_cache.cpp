#include "core/image_cache.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <vector>

#include "core/config.hpp"
#include "core/crypto.hpp"
#include "core/io_gate.hpp"

namespace fn {

ImageCache& ImageCache::instance() {
    static ImageCache c;
    return c;
}

void ImageCache::init(FnClient* client, const std::string& dir, size_t memBudget, size_t diskBudget, int maxConcurrent) {
    std::lock_guard<std::mutex> l(mu_);
    client_ = client;
    dir_ = dir;
    memBudget_ = memBudget;
    diskBudget_ = diskBudget;
    maxConcurrent_ = std::max(1, maxConcurrent);
    makeDirs(dir_);
}

std::string ImageCache::keyOf(const std::string& path, int width) const {
    return md5Hex(path + "@" + std::to_string(width));
}

void ImageCache::putMem(const std::string& key, ImageData d) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = mem_.find(key);
    if (it != mem_.end()) {
        memUsed_ -= it->second.data->size();
        lru_.erase(it->second.it);
        mem_.erase(it);
    }
    lru_.push_front(key);
    mem_[key] = {d, lru_.begin()};
    memUsed_ += d->size();
    while (memUsed_ > memBudget_ && lru_.size() > 1) {
        const std::string& victim = lru_.back();
        auto v = mem_.find(victim);
        memUsed_ -= v->second.data->size();
        mem_.erase(v);
        lru_.pop_back();
    }
}

ImageData ImageCache::get(const std::string& path, int width, std::string* err) {
    if (path.empty() || !client_) {
        if (err) *err = "没有图片";
        return nullptr;
    }
    std::string key = keyOf(path, width);
    {
        std::lock_guard<std::mutex> l(mu_);
        auto it = mem_.find(key);
        if (it != mem_.end()) {
            lru_.splice(lru_.begin(), lru_, it->second.it);
            return it->second.data;
        }
    }
    std::string file = dir_ + "/" + key;
    std::string bytes;
    if (readFile(file, bytes) && !bytes.empty()) {
        auto d = std::make_shared<const std::string>(std::move(bytes));
        putMem(key, d);
        return d;
    }
    {  // limit concurrent downloads
        std::unique_lock<std::mutex> l(mu_);
        cv_.wait(l, [this] { return running_ < maxConcurrent_; });
        running_++;
    }
    HttpResponse r = client_->fetch(client_->imageUrl(path, width));
    {
        std::lock_guard<std::mutex> l(mu_);
        running_--;
    }
    cv_.notify_one();
    if (!r.transportOk() || r.status != 200 || r.body.empty()) {
        if (err) *err = r.transportOk() ? "图片加载失败（HTTP " + std::to_string(r.status) + "）" : "网络错误：" + r.error;
        return nullptr;
    }
    writeFileAtomic(file, r.body);
    auto d = std::make_shared<const std::string>(std::move(r.body));
    putMem(key, d);
    return d;
}

void ImageCache::getAsync(const std::string& path, int width, Alive alive, std::function<void(ImageData)> cb) {
    ThreadPool::instance().post([this, path, width, alive, cb = std::move(cb)]() {
        if (alive && !alive->load()) return;  // scrolled away before it started
        ImageData d = get(path, width);
        runOnMain([d, alive, cb]() {
            if (alive && !alive->load()) return;
            cb(d);
        });
    });
}

size_t ImageCache::memoryBytes() const { std::lock_guard<std::mutex> l(mu_); return memUsed_; }
size_t ImageCache::memoryEntries() const { std::lock_guard<std::mutex> l(mu_); return mem_.size(); }

void ImageCache::clearMemory() {
    std::lock_guard<std::mutex> l(mu_);
    mem_.clear();
    lru_.clear();
    memUsed_ = 0;
}

void ImageCache::pruneDisk() {
    iogate::Op io;
    if (!io) return;
    struct F { std::string path; time_t mtime; size_t size; };
    std::vector<F> files;
    size_t total = 0;
    if (DIR* d = opendir(dir_.c_str())) {
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            std::string p = dir_ + "/" + e->d_name;
            struct stat st;
            if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                files.push_back({p, st.st_mtime, (size_t)st.st_size});
                total += (size_t)st.st_size;
            }
        }
        closedir(d);
    }
    if (total <= diskBudget_) return;
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return a.mtime < b.mtime; });
    for (auto& f : files) {
        if (total <= diskBudget_ * 8 / 10) break;
        if (std::remove(f.path.c_str()) == 0) total -= f.size;
    }
}

}  // namespace fn
