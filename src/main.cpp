#include "Job.hpp"
#include "BlockingQueue.hpp"
#include "ThreadPool.hpp"
#include "PriorityThreadPool.hpp"
#include "Deadlock.hpp"

#include <iostream>
#include <vector>
#include <memory>
#include <future>
#include <chrono>
#include <thread>
#include <atomic>

using Clock = std::chrono::steady_clock;
static double ms(Clock::duration d) {
    return std::chrono::duration<double, std::milli>(d).count();
}
static void banner(const char* t) {
    std::cout << "\n=== " << t << " ===\n";
}

static void demo_single_threaded() {
    banner("Single-threaded engine");
    SingleThreadJobEngine engine;
    std::vector<std::unique_ptr<Job>> jobs;
    jobs.push_back(std::make_unique<SumRangeJob>(1, 1000000));
    jobs.push_back(std::make_unique<PrimeCountJob>(1, 100000));
    jobs.push_back(std::make_unique<FailingJob>());
    for (auto& j : jobs) {
        JobResult r = engine.executeNow(*j);
        std::cout << "  " << j->name() << " -> success=" << r.success
                  << " value=" << r.value << " msg=\"" << r.message << "\"\n";
    }
}

static void demo_blocking_queue() {
    banner("Blocking queue (condition variable)");
    BlockingQueue<int> q;
    std::atomic<int> consumed{0};
    std::thread consumer([&]{
        int v;
        while (q.wait_pop(v)) ++consumed;
    });
    std::thread p1([&]{ for (int i = 0; i < 100; ++i) q.push(i); });
    std::thread p2([&]{ for (int i = 0; i < 100; ++i) q.push(i); });
    p1.join(); p2.join();
    q.close();
    consumer.join();
    std::cout << "  produced=200 consumed=" << consumed.load()
              << " (clean shutdown, no busy-wait)\n";
}

static void demo_thread_pool() {
    banner("Thread pool + futures + exception propagation");
    ThreadPool pool(4);
    std::vector<std::future<JobResult>> futures;

    for (int i = 0; i < 50; ++i) {
        if (i % 10 == 9) {
            futures.push_back(pool.submit([]{ FailingJob f; return f.run(); }));
        } else {
            futures.push_back(pool.submit([i]{
                PrimeCountJob j(1, 20000 + i * 100);
                return j.run();
            }));
        }
    }

    int ok = 0, failed = 0;
    for (auto& f : futures) {
        try {
            JobResult r = f.get();
            if (r.success) ++ok;
        } catch (const std::exception&) {
            ++failed;
        }
    }
    std::cout << "  workers=" << pool.workerCount()
              << " ok=" << ok << " failed(caught at get())=" << failed << "\n";
    std::cout << "  submitted=" << pool.submitted()
              << " completed=" << pool.completed() << "\n";
}

static void demo_deadlock_fixes() {
    banner("Deadlock fixes (ordering + scoped_lock)");
    Resource A{"A"}, B{"B"};
    deadlock_fixed_ordered(A, B);
    std::cout << "  consistent lock order: OK\n";
    deadlock_fixed_scoped(A, B);
    std::cout << "  scoped_lock: OK\n";
}

static void demo_cancellation() {
    banner("Cooperative cancellation + graceful shutdown");
    std::atomic<bool> cancelled{false};
    ThreadPool pool(4);
    std::vector<std::future<JobResult>> futures;
    std::vector<std::unique_ptr<LongRunningJob>> jobs;
    for (int i = 0; i < 4; ++i)
        jobs.push_back(std::make_unique<LongRunningJob>(100, cancelled));
    for (auto& j : jobs) {
        Job* p = j.get();
        futures.push_back(pool.submit([p]{ return p->run(); }));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    cancelled.store(true);
    int early = 0;
    for (auto& f : futures) if (!f.get().success) ++early;
    std::cout << "  cancelled early: " << early << "/4\n";
}

static void demo_priority() {
    banner("Priority scheduling (stable ties)");
    PriorityThreadPool pool(1);
    std::vector<int> order;
    std::mutex om;
    auto make = [&](int id){ return [&, id]{
        std::lock_guard<std::mutex> lk(om); order.push_back(id); return 0;
    }; };
    auto f1 = pool.submit(1, make(1));
    auto f2 = pool.submit(1, make(2));
    auto f3 = pool.submit(9, make(9));
    f1.get(); f2.get(); f3.get();
    pool.shutdown();
    std::cout << "  execution order: ";
    for (int id : order) std::cout << id << " ";
    std::cout << " (9 first; 1,2 stable)\n";
}

static void benchmark() {
    banner("Benchmark: serial vs 4-worker pool");
    const int N = 40;
    const int TRIALS = 5;
    auto heavy = [](int i){ PrimeCountJob j(1, 120000 + i * 500); return j.run(); };

    auto run_serial = [&]{
        volatile long long sink = 0;
        for (int i = 0; i < N; ++i) sink += heavy(i).value;
    };
    auto run_parallel = [&]{
        ThreadPool pool(4);
        std::vector<std::future<JobResult>> fs;
        for (int i = 0; i < N; ++i) fs.push_back(pool.submit([=]{ return heavy(i); }));
        for (auto& f : fs) f.get();
    };

    // Warm-up: fill caches, let CPU frequency ramp up.
    run_serial(); run_parallel();

    double serial = 1e18, parallel = 1e18;
    for (int t = 0; t < TRIALS; ++t) {
        auto a = Clock::now(); run_serial();   serial   = std::min(serial,   ms(Clock::now()-a));
        auto b = Clock::now(); run_parallel(); parallel = std::min(parallel, ms(Clock::now()-b));
    }

    double speedup = serial / parallel;
    std::cout << "  jobs=" << N << " workers=4 cores="
              << std::thread::hardware_concurrency() << " trials=" << TRIALS << "\n";
    std::cout << "  serial   : " << serial   << " ms\n";
    std::cout << "  4 workers: " << parallel << " ms\n";
    std::cout << "  speedup  : " << speedup << "x\n";

    // Scale check: 10,000 tiny jobs, pool stays bounded at 4 threads.
    auto t2 = Clock::now();
    {
        ThreadPool pool(4);
        std::vector<std::future<JobResult>> fs;
        fs.reserve(10000);
        for (int i = 0; i < 10000; ++i)
            fs.push_back(pool.submit([]{ SumRangeJob j(1, 1000); return j.run(); }));
        long long total = 0;
        for (auto& f : fs) total += f.get().value;
        std::cout << "  scale check: 10000 jobs, sum=" << total
                  << ", " << ms(Clock::now() - t2) << " ms\n";
    }
}

int main() {
    demo_single_threaded();
    demo_blocking_queue();
    demo_thread_pool();
    demo_deadlock_fixes();
    demo_cancellation();
    demo_priority();
    benchmark();
    std::cout << "\nAll demos completed; clean exit.\n";
    return 0;
}
