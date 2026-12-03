#pragma once
// Background work + hop back to the UI thread. Core has no borealis dependency: the app installs a
// dispatcher (brls::sync) with setMainDispatcher(); without one (CLI) callbacks run on the worker.
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "core/fnapi.hpp"

namespace fn {

class ThreadPool {
public:
    static ThreadPool& instance();  // lazily started, 4 workers
    explicit ThreadPool(int n);
    ~ThreadPool();
    void post(std::function<void()> job);

private:
    void loop();
    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> q_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool stop_ = false;
};

void setMainDispatcher(std::function<void(std::function<void()>)> d);
void runOnMain(std::function<void()> job);

// Set to false when the view that started a request is destroyed; callbacks then do nothing.
using Alive = std::shared_ptr<std::atomic<bool>>;
inline Alive makeAlive() { return std::make_shared<std::atomic<bool>>(true); }

template <class T>
struct Result {
    bool ok = false;
    T value{};
    std::string error;  // Chinese, user-presentable
    FnError::Kind kind = FnError::Server;
    bool expired() const { return !ok && kind == FnError::Expired; }
};

// Runs `work` on the pool; delivers a Result<T> on the main thread unless `alive` was cleared.
// Exceptions become Result.error (FnError message, or generic text).
template <class T>
void async(std::function<T()> work, std::function<void(Result<T>)> done, Alive alive = nullptr) {
    ThreadPool::instance().post([work = std::move(work), done = std::move(done), alive]() {
        Result<T> r;
        try {
            r.value = work();
            r.ok = true;
        } catch (const FnError& e) {
            r.error = e.what();
            r.kind = e.kind;
        } catch (const std::exception& e) {
            r.error = std::string("出错了：") + e.what();
        }
        runOnMain([r = std::move(r), done = std::move(done), alive]() mutable {
            if (alive && !alive->load()) return;
            done(std::move(r));
        });
    });
}

}  // namespace fn
