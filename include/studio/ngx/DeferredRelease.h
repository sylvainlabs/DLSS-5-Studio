// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <unknwn.h>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace studio::ngx {
// Releases GPU resources on its own thread. Ten seconds after it is created the NR model gives
// back its loading memory inside Evaluate, and destroying that allocation held the picture for
// 60-130 ms (field log 2026-12-31, once after each preset change).
class DeferredRelease {
    std::mutex mutex_;
    std::condition_variable wake_, idle_;
    std::vector<IUnknown*> queue_;
    uint64_t released_ = 0;
    bool busy_ = false, stop_ = false;
    std::thread thread_;
    void run() {
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (queue_.empty()) return;
            std::vector<IUnknown*> now; now.swap(queue_); busy_ = true;
            lock.unlock();
            for (auto* resource : now) resource->Release();
            lock.lock();
            released_ += now.size(); busy_ = false;
            if (queue_.empty()) idle_.notify_all();
        }
    }
public:
    DeferredRelease() = default;
    DeferredRelease(const DeferredRelease&) = delete;
    DeferredRelease& operator=(const DeferredRelease&) = delete;
    ~DeferredRelease() {
        { const std::lock_guard lock(mutex_); stop_ = true; }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    // Takes over the caller's reference. Without a thread or memory it is released here.
    void add(IUnknown* resource) noexcept {
        if (!resource) return;
        try {
            const std::lock_guard lock(mutex_);
            if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
            queue_.push_back(resource);
        } catch (...) { resource->Release(); return; }
        wake_.notify_one();
    }
    // Everything added so far is released when this returns: call it before the module that
    // gave the resources, or their device, goes away.
    uint64_t flush() {
        std::unique_lock lock(mutex_);
        idle_.wait(lock, [this] { return queue_.empty() && !busy_; });
        return released_;
    }
};
}
