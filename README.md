# Concurrent Job Processing System

A thread pool in C++17 for parallel execution of CPU-bound jobs.

## Features

- **Thread pool** — fixed worker count, jobs queue instead of spawning threads
- **Blocking queue** — mutex + condition variable, workers sleep at zero CPU when idle
- **Async dispatch** — `submit()` returns `std::future`, caller is never blocked
- **Exception propagation** — a throwing job surfaces at `future.get()`, not `std::terminate`
- **Deadlock demonstration** — reproduces a lock-order bug, fixes it with consistent ordering and `std::scoped_lock`
- **Priority scheduling** — `std::priority_queue` with sequence-number tie-breaking for FIFO within levels
- **Cooperative cancellation** — `std::atomic<bool>` flag, jobs check and return early
- **Benchmarking** — warm-up + best-of-5 trials, measures ~3.5x speedup with 4 workers

## Build & Run

```bash
cd src
make run
```

Requires a C++17 compiler with pthreads (GCC, Clang, MSVC).

## Structure

```
src/
  Job.hpp               — Job interface, concrete jobs (sum, primes, failing, cancellable)
  BlockingQueue.hpp     — Thread-safe queue with cv-based blocking
  ThreadPool.hpp        — Fixed-size pool, future-based submit
  PriorityThreadPool.hpp — Priority queue variant with stable ordering
  Deadlock.hpp          — Bug + two fixes side by side
  main.cpp              — All demos + benchmark
```

## Benchmark Output (example)

```
=== Benchmark: serial vs 4-worker pool ===
  jobs=40 workers=4 cores=10 trials=5
  serial   : 1823.4 ms
  4 workers: 521.2 ms
  speedup  : 3.50x
  scale check: 10000 jobs, sum=5005000, 48.3 ms
```

Sub-4x speedup is expected — Amdahl's Law accounts for the serial overhead in the submit path and queue mutex.
