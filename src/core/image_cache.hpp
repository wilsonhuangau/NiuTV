#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "core/fnapi.hpp"
#include "core/threads.hpp"

namespace fn {

using ImageData = std::shared_ptr<const std::string>;  // encoded bytes (jpeg / png / webp), as served

class ImageCache {
public:
    static ImageCache& instance();
    // dir: disk cache directory; client must outlive the cache. memBudget in bytes.
    void init(FnClient* client, const std::string& dir, size_t memBudget = 24u << 20, size_t diskBudget = 256u << 20,
              int maxConcurrent = 4);

    // Blocking. Memory LRU -> disk -> network. Returns null on failure (error text in *err).
    ImageData get(const std::string& path, int width, std::string* err = nullptr);
    // Async: callback on the main thread (null data on failure) unless `alive` was cleared.
    void getAsync(const std::string& path, int width, Alive alive, std::function<void(ImageData)> cb);

    size_t memoryBytes() const;
    size_t memoryEntries() const;
    void clearMemory();
    void pruneDisk();  // delete oldest files until under budget

private:
    std::string keyOf(const std::string& path, int width) const;
    void putMem(const std::string& key, ImageData d);

    FnClient* client_ = nullptr;
    std::string dir_;
    size_t memBudget_ = 0, diskBudget_ = 0, memUsed_ = 0;
    int maxConcurrent_ = 4, running_ = 0;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::list<std::string> lru_;  // most recent first
    struct Entry { ImageData data; std::list<std::string>::iterator it; };
    std::unordered_map<std::string, Entry> mem_;
};

}  // namespace fn
