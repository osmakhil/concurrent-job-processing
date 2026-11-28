#pragma once
#include <string>
#include <stdexcept>
#include <atomic>
#include <thread>
#include <chrono>

struct JobResult {
    bool        success = false;
    std::string message = "";
    long long   value   = 0;
};

class Job {
public:
    virtual ~Job() = default;
    virtual JobResult run() = 0;
    virtual const char* name() const = 0;
};

class SumRangeJob : public Job {
public:
    SumRangeJob(long long l, long long r) : l_(l), r_(r) {}
    JobResult run() override {
        long long s = 0;
        for (long long i = l_; i <= r_; ++i) s += i;
        return {true, "OK", s};
    }
    const char* name() const override { return "SumRangeJob"; }
private:
    long long l_, r_;
};

class PrimeCountJob : public Job {
public:
    PrimeCountJob(long long l, long long r) : l_(l), r_(r) {}
    JobResult run() override {
        long long count = 0;
        for (long long n = std::max<long long>(2, l_); n <= r_; ++n) {
            bool prime = true;
            for (long long d = 2; d * d <= n; ++d)
                if (n % d == 0) { prime = false; break; }
            if (prime) ++count;
        }
        return {true, "OK", count};
    }
    const char* name() const override { return "PrimeCountJob"; }
private:
    long long l_, r_;
};

class FailingJob : public Job {
public:
    JobResult run() override {
        throw std::runtime_error("intentional failure");
    }
    const char* name() const override { return "FailingJob"; }
};

// Cooperative cancellation: the job checks an external flag each iteration.
class LongRunningJob : public Job {
public:
    LongRunningJob(int steps, const std::atomic<bool>& cancelled)
        : steps_(steps), cancelled_(cancelled) {}
    JobResult run() override {
        for (int i = 0; i < steps_; ++i) {
            if (cancelled_.load()) return {false, "cancelled early", i};
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return {true, "OK", steps_};
    }
    const char* name() const override { return "LongRunningJob"; }
private:
    int steps_;
    const std::atomic<bool>& cancelled_;
};

class SingleThreadJobEngine {
public:
    JobResult executeNow(Job& job) {
        try {
            return job.run();
        } catch (const std::exception& e) {
            return {false, std::string("Failed: ") + e.what(), 0};
        }
    }
};
