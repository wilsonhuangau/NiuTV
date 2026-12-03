#include "core/threads.hpp"

namespace fn {

ThreadPool& ThreadPool::instance() {
    static ThreadPool* p = new ThreadPool(4);  // intentionally leaked: workers may outlive statics
    return *p;
}

ThreadPool::ThreadPool(int n) {
    for (int i = 0; i < n; i++) workers_.emplace_back([this] { loop(); });
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    for (auto& t : workers_) t.join();
}

void ThreadPool::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> l(mu_);
        q_.push(std::move(job));
    }
    cv_.notify_one();
}

void ThreadPool::loop() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [this] { return stop_ || !q_.empty(); });
            if (stop_ && q_.empty()) return;
            job = std::move(q_.front());
            q_.pop();
        }
        job();
    }
}

static std::mutex g_dispMu;
static std::function<void(std::function<void()>)> g_dispatcher;

void setMainDispatcher(std::function<void(std::function<void()>)> d) {
    std::lock_guard<std::mutex> l(g_dispMu);
    g_dispatcher = std::move(d);
}

void runOnMain(std::function<void()> job) {
    std::function<void(std::function<void()>)> d;
    {
        std::lock_guard<std::mutex> l(g_dispMu);
        d = g_dispatcher;
    }
    if (d) d(std::move(job));
    else job();
}

}  // namespace fn
