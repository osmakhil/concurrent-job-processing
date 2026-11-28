#pragma once
#include <queue>
#include <mutex>
#include <condition_variable>
#include <utility>

template <typename T>
class BlockingQueue {
public:
    bool push(const T& item) {
        {
            std::lock_guard<std::mutex> lk(m_);
            if (closed_) return false;
            q_.push(item);
        }
        cv_.notify_one();
        return true;
    }

    // Blocks until an item is available or the queue is closed and drained.
    bool wait_pop(T& out) {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [this]{ return closed_ || !q_.empty(); });
        if (q_.empty()) return false;
        out = std::move(q_.front());
        q_.pop();
        return true;
    }

    void close() {
        {
            std::lock_guard<std::mutex> lk(m_);
            closed_ = true;
        }
        cv_.notify_all();
    }

private:
    std::mutex              m_;
    std::condition_variable cv_;
    std::queue<T>           q_;
    bool                    closed_ = false;
};
