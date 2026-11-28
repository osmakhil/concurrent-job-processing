#pragma once
#include "BlockingQueue.hpp"
#include <vector>
#include <thread>
#include <future>
#include <functional>
#include <memory>
#include <atomic>
#include <stdexcept>
#include <type_traits>

class ThreadPool {
public:
    explicit ThreadPool(std::size_t numWorkers) {
        if (numWorkers == 0) numWorkers = 1;
        workers_.reserve(numWorkers);
        for (std::size_t i = 0; i < numWorkers; ++i)
            workers_.emplace_back([this] { workerLoop(); });
    }

    ~ThreadPool() { shutdown(); }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    template <class F>
    auto submit(F&& f) -> std::future<std::invoke_result_t<F>> {
        using R = std::invoke_result_t<F>;

        // shared_ptr because packaged_task is move-only but std::function
        // needs a copyable target (fixed in C++23 with move_only_function).
        auto task = std::make_shared<std::packaged_task<R()>>(std::forward<F>(f));
        std::future<R> fut = task->get_future();

        bool accepted = queue_.push([task] { (*task)(); });
        if (!accepted) throw std::runtime_error("submit on a stopped pool");

        ++submitted_;
        return fut;
    }

    void shutdown() {
        queue_.close();
        for (auto& t : workers_)
            if (t.joinable()) t.join();
    }

    int submitted()  const { return submitted_.load(); }
    int completed()  const { return completed_.load(); }
    std::size_t workerCount() const { return workers_.size(); }

private:
    void workerLoop() {
        std::function<void()> task;
        while (queue_.wait_pop(task)) {
            try { task(); } catch (...) { }
            ++completed_;
        }
    }

    BlockingQueue<std::function<void()>> queue_;
    std::vector<std::thread>             workers_;
    std::atomic<int>                     submitted_{0};
    std::atomic<int>                     completed_{0};
};
