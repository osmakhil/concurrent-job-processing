#pragma once
#include <mutex>
#include <thread>
#include <chrono>
#include <string>

struct Resource {
    explicit Resource(std::string n) : name(std::move(n)) {}
    std::string name;
    std::mutex  m;
};

// Bug: opposite lock ordering causes circular wait.
inline void deadlock_buggy(Resource& A, Resource& B) {
    std::thread t1([&]{
        std::lock_guard<std::mutex> a(A.m);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> b(B.m);
    });
    std::thread t2([&]{
        std::lock_guard<std::mutex> b(B.m);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> a(A.m);
    });
    t1.join(); t2.join();
}

// Fix 1: consistent lock order everywhere.
inline void deadlock_fixed_ordered(Resource& A, Resource& B) {
    auto work = [&]{
        std::lock_guard<std::mutex> a(A.m);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> b(B.m);
    };
    std::thread t1(work), t2(work);
    t1.join(); t2.join();
}

// Fix 2: scoped_lock acquires both atomically (C++17).
inline void deadlock_fixed_scoped(Resource& A, Resource& B) {
    auto work = [&]{
        std::scoped_lock lk(A.m, B.m);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    };
    std::thread t1(work), t2(work);
    t1.join(); t2.join();
}
