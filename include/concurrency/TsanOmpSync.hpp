#pragma once
// Making OpenMP's fork/join visible to ThreadSanitizer.
//
// The OpenMP spec guarantees that everything the master did before
// `#pragma omp parallel` happens-before the team's work (fork), and that all
// team work happens-before the code after the region (join). GCC's libgomp
// implements this with futexes that are NOT instrumented for TSan, so TSan
// cannot see those edges and reports false data races on, e.g., objects the
// master constructed before the region.
//
// We re-create exactly those two edges with C++ atomics, which TSan does
// understand:
//   fork : master  store(release)  ->  each worker load(acquire)
//   join : each worker fetch_add(acq_rel)  ->  master load(acquire)
// (the fetch_adds form a release sequence, so the master's acquire load
// synchronises with every worker).
// This adds NO synchronisation that OpenMP does not already provide; it only
// lets TSan check the rest of the code for *real* races. Outside TSan builds
// all members compile to nothing.
#include <atomic>

#if defined(__SANITIZE_THREAD__)
#define DC_TSAN_ENABLED 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define DC_TSAN_ENABLED 1
#endif
#endif

namespace dc {

// The atomics are STATIC on purpose: a worker must be able to perform the
// acquire before it reads anything the master wrote - including libgomp's
// argument block that carries pointers to the region's shared variables.
// After an acquire load, the compiler may not hoist later loads above it.
class TsanOmpSync {
public:
#ifdef DC_TSAN_ENABLED
    static void beforeFork() noexcept { fork_.fetch_add(1, std::memory_order_acq_rel); }
    static void workerStart() noexcept { (void)fork_.load(std::memory_order_acquire); }
    static void workerEnd() noexcept { join_.fetch_add(1, std::memory_order_acq_rel); }
    static void afterJoin() noexcept { (void)join_.load(std::memory_order_acquire); }

private:
    static inline std::atomic<long> fork_{0};
    static inline std::atomic<long> join_{0};
#else
    static void beforeFork() noexcept {}
    static void workerStart() noexcept {}
    static void workerEnd() noexcept {}
    static void afterJoin() noexcept {}
#endif
};

} // namespace dc
