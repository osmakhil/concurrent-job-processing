#pragma once
#include <queue>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <atomic>
#include <cstdint>
#include <type_traits>

class PriorityThreadPool {
public:
    explicit PriorityThreadPool(std::size_t numWorkers) {
        if (numWorkers == 0) numWorkers = 1;
        for (std::size_t i = 0; i < numWorkers; ++i)
            workers_.emplace_back([this] { workerLoop(); });
    }
    ~PriorityThreadPool() { shutdown(); }

    // Higher priority value = runs sooner.
    template <class F>
    auto submit(int priority, F&& f) -> std::future<std::invoke_result_t<F>> {
        using R = std::invoke_result_t<F>;
        auto task = std::make_shared<std::packaged_task<R()>>(std::forward<F>(f));
        auto fut  = task->get_future();
        {
            std::lock_guard<std::mutex> lk(m_);
            heap_.push(Item{priority, seq_++, [task]{ (*task)(); }});
        }
        cv_.notify_one();
        return fut;
    }

    void shutdown() {
        { std::lock_guard<std::mutex> lk(m_); closed_ = true; }
        cv_.notify_all();
        for (auto& t : workers_) if (t.joinable()) t.join();
    }

private:
    struct Item {
        int                     priority;
        std::uint64_t           seq;      // tie-breaker: FIFO within same level
        std::function<void()>   task;
    };
    struct Cmp {
        bool operator()(const Item& a, const Item& b) const {
            if (a.priority != b.priority) return a.priority < b.priority;
            return a.seq > b.seq;
        }
    };

    void workerLoop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [this]{ return closed_ || !heap_.empty(); });
                if (heap_.empty()) return;
                task = std::move(const_cast<Item&>(heap_.top()).task);
                heap_.pop();
            }
            try { task(); } catch (...) {}
        }
    }

    std::priority_queue<Item, std::vector<Item>, Cmp> heap_;
    std::vector<std::thread> workers_;
    std::mutex               m_;
    std::condition_variable  cv_;
    std::uint64_t            seq_ = 0;
    bool                     closed_ = false;
};
