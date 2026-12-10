# Concurrent Job Processing — 1-Hour Revision Sheet

---

## 1. THE PITCH (30 seconds)

"I built a concurrent job processing system in C++17 — a fixed thread pool with a blocking queue, futures for async result delivery, and priority scheduling. The interesting technical problem was type erasure: getting a move-only packaged_task into std::function using a shared_ptr. The system sustains 2.2M jobs/sec across 100K submissions, handles deadlock-safe transfers with scoped_lock, and shuts down gracefully with cooperative cancellation. Measured 4.1x scaling with 4 workers on CPU-bound work."

---

## 2. WHAT YOU BUILT (the story, not a list)

Started with a clean job interface — polymorphism, single-threaded — to prove the design before adding concurrency. Added a shared queue and hit data races, fixed with a mutex. Workers were polling at 100% CPU, so added condition variables — now they sleep at zero cost. Built the pool: 4 fixed workers, submit returns a future. Reproduced a lock-order deadlock, fixed it with consistent ordering and scoped_lock. Added priority scheduling. Finally, graceful shutdown and cooperative cancellation, since you can't force-kill a C++ thread.

---

## 3. TERMS YOU MUST KNOW (plain language + formal line)

### Threading Basics

**Thread** — A separate path of execution inside your program. Has its own stack, shares heap memory with other threads.
*"A thread is an independent sequence of execution within a process, sharing the process's address space."*

**Process vs Thread** — Process is isolated (own memory, expensive to create). Thread is shared (same memory, cheap, but risk of data races).

**Context Switch** — OS saves one thread's state, loads another's. Costs 1-10μs + cold cache.

**Concurrency vs Parallelism** — Concurrency: multiple tasks in progress (could be interleaved on one core). Parallelism: multiple tasks running at the exact same instant on different cores.

### Synchronization

**Data Race** — Two threads access same memory, at least one writes, no synchronization. In C++ this is undefined behaviour — not wrong answer, literally anything can happen.
*"A data race is concurrent unsynchronized access to a shared variable where at least one access is a write, resulting in undefined behaviour per the C++ memory model."*

**Mutex** — Mutual exclusion lock. Only one thread holds it at a time. Others block until it's released.

**lock_guard** — RAII wrapper for a mutex. Locks on creation, unlocks on destruction. Can't forget to unlock, even if an exception is thrown.
*"lock_guard provides RAII-based mutex ownership — it acquires the lock in its constructor and releases it in its destructor, guaranteeing exception-safe unlocking."*

**unique_lock** — Like lock_guard but can be unlocked/relocked manually. Required for condition variables because cv.wait() needs to unlock the mutex while sleeping.

**scoped_lock (C++17)** — Locks multiple mutexes atomically using a deadlock-avoidance algorithm. Caller never thinks about ordering.

**std::atomic** — A variable safe to read/write from multiple threads without a mutex. `++` on atomic compiles to one CPU instruction (`lock inc` on x86). Used for counters — faster than mutex for simple operations.

### Condition Variable

**What it is** — A "wake me up when something changes" mechanism. Thread sleeps at 0% CPU, wakes instantly when signalled.
*"A condition variable allows a thread to block until a predicate becomes true, sleeping at zero CPU cost and waking with microsecond latency on notification."*

**Why it needs a mutex** — The check-then-sleep must be atomic. Without it, a producer could push between your check ("queue empty") and your sleep — the notify is lost, you sleep forever.

**Predicate lambda** — `cv.wait(lock, [&]{ return !q_.empty(); })` — a while loop in disguise. Re-checks on every wake. Protects against spurious wakeups (OS wakes you for no reason) and lost wakeups (notify fired before wait was called).

**notify_one** — Wakes one sleeping thread. Use for single-item push.
**notify_all** — Wakes all sleeping threads. Use for shutdown.
**Thundering herd** — If you notify_all on every push, N-1 workers wake up for nothing. Use notify_one to avoid this.

### Futures & Async

**std::future** — A receipt for a result that isn't ready yet. `get()` blocks until the result arrives, or re-throws if the job threw an exception.
*"A future is a synchronization primitive that provides a mechanism to access the result of an asynchronous operation."*

**std::packaged_task** — A box that holds a callable and connects it to a future. When you run it, the result (or exception) goes into the future automatically.

**std::promise** — The write end of a future. packaged_task creates one internally. promise.set_value() deposits the result, future.get() reads it.

**std::function<void()>** — A type-erased container that holds any callable with no arguments and no return value. The queue stores this type so it can hold any kind of job.

### The shared_ptr trick

**The problem:** The queue stores `std::function<void()>`. `std::function` requires copyable contents. `std::packaged_task` is move-only (it owns a unique connection to its future). Can't put a move-only thing in a copy-required wrapper.

**The fix:** Wrap the packaged_task in a `shared_ptr`. shared_ptr is always copyable — copying it just increments a reference count, the actual packaged_task is never copied. When the last copy dies, the packaged_task is deleted.

*"I used shared_ptr to bridge the ownership mismatch — packaged_task is move-only but std::function requires copyable targets. The shared_ptr makes the lambda copyable by sharing ownership. C++23's move_only_function eliminates this workaround."*

### Templates

**What the template does on submit()** — Lets the compiler figure out the return type of whatever callable you pass. If your lambda returns `JobResult`, the compiler generates a `packaged_task<JobResult()>` and `future<JobResult>`. If it returns `int`, it generates those for `int`. You write submit() once, the compiler stamps out versions for each return type.

**std::invoke_result_t<F>** — Compile-time: "what does calling F return?" Used to create the right packaged_task and future types.

**std::forward<F>(f)** — Passes f exactly as the caller gave it. If they passed a temporary, move it (cheap). If they passed a named variable, copy it (safe). Avoids unnecessary copies of lambdas that capture big data.

### Deadlock

**Four Coffman conditions (all four needed):**
1. Mutual exclusion — only one thread holds the lock
2. Hold and wait — hold one lock while waiting for another
3. No preemption — OS can't force-release a lock
4. Circular wait — T1 waits for T2, T2 waits for T1

Break any one → deadlock impossible. Your fixes break circular wait.

**Fix 1: Consistent ordering** — Every thread locks A before B. No cycle possible. Simple but fragile in large codebases.
**Fix 2: scoped_lock** — Locks both atomically. Try-and-back-off internally. Can't get it wrong.

### Priority Scheduling

**priority_queue** — A heap where the highest-priority item pops first. O(log n) push and pop.
**Sequence number** — Tie-breaker for same-priority jobs. Lower seq (submitted earlier) pops first = FIFO within a level.
**Starvation** — Under continuous high-priority work, low-priority jobs never run. Fix: aging (gradually increase waiting jobs' effective priority).

### Cancellation & Shutdown

**Cooperative cancellation** — Job checks an `atomic<bool>` flag each iteration. Caller sets the flag, job returns early. Clean — all destructors run, no corruption.
*"Cancellation is cooperative because C++ has no safe thread termination primitive. The job observes an atomic flag and returns early — the decision to cancel belongs to the caller, not the job."*

**Graceful shutdown (drain)** — Close queue → workers finish remaining jobs → queue empties → workers exit → join. No work lost. RAII destructor guarantees this even if an exception is thrown.

### Performance

**Amdahl's Law** — `Speedup = 1 / (S + (1-S)/P)`. S = serial fraction, P = processors. With 3% serial and 4 workers: theoretical max = 3.67x. The serial part (queue mutex, submit path, result collection) caps the speedup.

**Why 4.1x (slightly super-linear)?** — Cache effects. Each worker handles a quarter of the data, which fits in L2 cache better than the whole dataset. Fewer cache misses per job = each worker is slightly more efficient.

**Gustafson's Law** — If you scale the problem with the processors, the serial fraction shrinks. Amdahl assumes fixed problem size. Gustafson is usually more relevant for real workloads.

---

## 4. RESUME BULLET DEFENSE

### Bullet 1: "2.2M jobs/sec across 100K submissions"
100K small jobs on 4 workers in ~45ms. That's the scheduling throughput ceiling — push + pop + run cycle is ~0.45μs per job. Proves the pool's overhead is minimal and memory management is correct at scale (100K futures created, all resolved, no leak).

### Bullet 2: "Producer-consumer pipeline, eliminating busy-waiting"
Main thread produces (submit), workers consume (wait_pop + run). CV replaces polling loop — 400% idle CPU → 0%. Workers are in kernel BLOCKED state when idle, not on a CPU core at all.

### Bullet 3: "Deadlock safe transfers, 4,000 transfers"
scoped_lock acquires both mutexes atomically. 4,000 transfers is a stress test — one success could be timing luck, 4,000 proves the fix is real. Any ordering bug that happens 1-in-100 would trigger ~40 times.

### Bullet 4: "8s → 1.0s shutdown, 4.1x scaling"
Without cancellation: long-running jobs run to completion = 8s total. With cooperative cancellation: flag set at ~1s, jobs check and return early. 4.1x scaling from 4 workers with cache-effect boost.

---

## 5. INTERVIEW Q&A — RAPID FIRE

### Project-Level

**Q: Tell me about your project.**
"A C++17 thread pool — 4 workers sharing a blocking queue. Submit returns a future, workers sleep on a condition variable when idle. I handled deadlock, priority scheduling, and cooperative cancellation. 4.1x speedup on CPU-bound work."

**Q: Why C++17?**
"scoped_lock for deadlock avoidance, invoke_result_t for return type deduction, and class template argument deduction. These don't exist in C++14."

**Q: What was the hardest part?**
"Type erasure for the submit path. packaged_task is move-only, std::function needs copyable. The shared_ptr workaround is non-obvious — C++23 added move_only_function specifically to fix this."

### Threading

**Q: Thread vs process?**
"Threads share memory — cheap, fast, but risk data races. Processes are isolated — expensive, communicate via IPC, no shared-memory bugs."

**Q: What is a data race?**
"Two threads access the same location, at least one writes, no synchronization. In C++ that is undefined behaviour, not just a wrong answer."

**Q: Why not thread-per-job?**
"Thread creation is 20-50μs. At 100K jobs that's 2-5 seconds just on creation. Plus 100K threads competing for 4 cores — the scheduler drowns. A pool reuses 4 threads."

### Synchronization

**Q: What is RAII?**
"Tie resource lifetime to object lifetime. lock_guard locks on construction, unlocks on destruction. Can't forget to release, even on exception."

**Q: lock_guard vs unique_lock?**
"lock_guard is simpler — one mutex, can't unlock manually. unique_lock supports manual unlock/relock, which cv.wait() needs."

**Q: What is a condition variable?**
"A mechanism that lets a thread sleep at zero CPU until a condition is true. cv.wait(lock, predicate) sleeps, re-checks the predicate on each wake, handles spurious and lost wakeups."

**Q: What is a spurious wakeup?**
"The OS wakes a thread for no reason. The predicate catches it — re-checks, sees the condition is still false, goes back to sleep."

**Q: notify_one vs notify_all?**
"notify_one wakes one thread — use for single push. notify_all wakes all — use for shutdown. notify_all on every push causes thundering herd."

### Futures

**Q: How does submit work?**
"Template deduces the return type. Creates a packaged_task wrapped in shared_ptr for type erasure. Gets the future, pushes the task into the queue, returns the future. Caller is never blocked."

**Q: What if a job throws on a worker?**
"packaged_task captures the exception into the shared state. Worker's catch(...) prevents std::terminate. Caller gets the exception re-thrown at future.get()."

**Q: What if get() is never called?**
"Result sits in the shared state. When the future is destroyed, it's cleaned up. No leak, but you wasted the computation."

**Q: Can two threads call get() on the same future?**
"No. get() can only be called once — it moves the result out. Use std::shared_future for multiple readers."

### Deadlock

**Q: What is deadlock?**
"Two threads each hold what the other needs. Requires all four Coffman conditions: mutual exclusion, hold-and-wait, no preemption, circular wait."

**Q: How did you fix it?**
"Two ways. Consistent ordering — both threads lock A then B, no cycle possible. scoped_lock — locks both atomically using try-and-back-off, caller doesn't think about order."

**Q: What is priority inversion?**
"High-priority thread waits for a lock held by low-priority thread, which is preempted by medium-priority. Fix: priority inheritance — lock holder temporarily gets the waiter's priority. Famously crashed the Mars Pathfinder."

### Cancellation

**Q: Why not just kill the thread?**
"Unsafe. TerminateThread skips destructors, leaves mutexes locked, corrupts state. Cancellation must be cooperative — the job checks an atomic flag and returns early."

**Q: How does your pool shut down?**
"Destructor calls queue.close() — sets closed flag, notify_all wakes every worker. Workers drain remaining jobs, then exit. join() waits for each. RAII guarantees this."

### Performance

**Q: Why not exactly 4x with 4 workers?**
"Amdahl's Law. The submit path, queue mutex, and result collection are serial. With ~3% serial fraction, the theoretical ceiling is 3.67x."

**Q: What is Gustafson's Law?**
"Amdahl assumes fixed problem size. Gustafson says if you scale the problem with the processors, the serial fraction shrinks. More realistic for production workloads."

**Q: What would you improve?**
"Lock-free queue or work stealing to reduce contention. Bounded queue with backpressure. std::jthread and stop_token from C++20. Profiling with perf to measure where the serial time actually goes."

---

## 6. FOLLOW-UP CHAINS (how interviewers drill down)

```
"Tell me about your project"
 └→ "How does submit work?"
     └→ "Why shared_ptr?"
         └→ "What about C++23?"
     └→ "What if the job throws?"
         └→ "What is std::terminate?"

 └→ "What is the speedup?"
     └→ "Why not 4x?"
         └→ "What is Amdahl's Law?"
             └→ "What is Gustafson's Law?"

 └→ "How do workers wait?"
     └→ "What is a condition variable?"
         └→ "What is a spurious wakeup?"
         └→ "notify_one vs notify_all?"
             └→ "What is thundering herd?"

 └→ "What about deadlock?"
     └→ "Name the four conditions"
         └→ "How does scoped_lock avoid it?"
     └→ "What is priority inversion?"

 └→ "Can you cancel a running job?"
     └→ "Why not kill the thread?"
         └→ "What does C++20 add?"
```

If you can go 3 levels deep on any branch, you've demonstrated mastery.
