#pragma once
#include <windows.h>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

namespace aegis {
// Shared by UI and workers. WM notifications carry no owned pointers; closure
// and posting serialize under one lock to prevent posting to a recycled HWND.
class AsyncText {
public:
    void attach(HWND target, UINT message) {
        std::lock_guard<std::mutex> lock(mutex_);
        target_ = target;
        message_ = message;
    }
    void post(std::string text) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!target_) return;
        queue_.push_back(std::move(text));
        if (!PostMessageW(target_, message_, 0, 0)) queue_.pop_back();
    }
    std::deque<std::string> take() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::deque<std::string> result;
        result.swap(queue_);
        return result;
    }
    void close() {
        std::lock_guard<std::mutex> lock(mutex_);
        target_ = nullptr;
        queue_.clear();
    }
private:
    std::mutex mutex_;
    HWND target_ = nullptr;
    UINT message_ = 0;
    std::deque<std::string> queue_;
};
}
