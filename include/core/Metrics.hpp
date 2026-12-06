#pragma once
#include <cstdint>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace dc {

/// Counters owned by ONE thread.
///
/// WHY no atomics/locks: each OpenMP thread only ever writes its own
/// ThreadMetrics (indexed by omp_get_thread_num()). The master reads them only
/// after the parallel region has ended, and the implicit barrier at the end of
/// the region guarantees all writes are visible ("happens-before").
///
/// WHY alignas(64): the per-thread structs sit next to each other in a vector;
/// without padding, two threads updating counters in the same 64-byte cache
/// line would keep invalidating each other's cache ("false sharing") even
/// though they never touch the same variable.
struct alignas(64) ThreadMetrics {
    std::uint64_t pages = 0;          ///< fetch attempts
    std::uint64_t pagesOk = 0;        ///< 2xx HTML pages parsed
    std::uint64_t bytes = 0;
    std::uint64_t errors = 0;         ///< transport errors + non-2xx
    std::uint64_t nonHtml = 0;
    std::uint64_t robotsBlocked = 0;
    std::uint64_t duplicates = 0;     ///< redirect targets already seen / forwarded
    std::uint64_t linksFound = 0;
    std::uint64_t linksMalformed = 0;
    std::uint64_t linksLocal = 0;     ///< new URLs enqueued locally
    std::uint64_t linksRemote = 0;    ///< URLs routed to other ranks
    double fetchMs = 0;
    double parseMs = 0;
    double politenessMs = 0;
    double busyMs = 0;
    double idleMs = 0;                ///< waiting for work / for other threads
};

// X-macro: one list drives the struct, the JSON output and the MPI packing,
// so they can never get out of sync.
#define DC_RANK_METRIC_FIELDS(X)                                               \
    X(rank) X(threads) X(pages) X(pagesOk) X(bytes) X(errors) X(nonHtml)       \
    X(robotsBlocked) X(duplicates) X(linksFound) X(linksMalformed)             \
    X(linksLocal) X(linksRemote) X(fetchMs) X(parseMs) X(politenessMs)         \
    X(busyMs) X(idleMs)                                                        \
    X(urlsSent) X(urlsReceived) X(urlsAccepted) X(bytesSent) X(bytesReceived)  \
    X(messagesSent) X(rounds) X(crawlMs) X(commMs) X(syncWaitMs) X(wallMs)     \
    X(visitedSize) X(visitedBytes) X(robotsFetches) X(frontierLeft)

/// Per-rank summary. All fields are doubles so the whole struct can be sent
/// as ONE contiguous MPI_DOUBLE array with a single MPI_Gather.
struct RankMetrics {
#define DC_DECLARE_FIELD(name) double name = 0;
    DC_RANK_METRIC_FIELDS(DC_DECLARE_FIELD)
#undef DC_DECLARE_FIELD

    static constexpr std::size_t kFieldCount = 0
#define DC_COUNT_FIELD(name) + 1
        DC_RANK_METRIC_FIELDS(DC_COUNT_FIELD)
#undef DC_COUNT_FIELD
        ;

    std::vector<double> pack() const;
    static RankMetrics unpack(const double* data);
    nlohmann::json toJson() const;
};

/// Metrics of one rank: one ThreadMetrics per thread + rank-level counters.
class Metrics {
public:
    Metrics(int rank, int threads);

    ThreadMetrics&       thread(int tid)       { return perThread_.at(static_cast<std::size_t>(tid)); }
    const ThreadMetrics& thread(int tid) const { return perThread_.at(static_cast<std::size_t>(tid)); }
    int threadCount() const noexcept { return static_cast<int>(perThread_.size()); }

    /// Rank-level counters (only touched by the master thread).
    RankMetrics& rank() noexcept { return rank_; }

    /// Fold the per-thread counters into a RankMetrics snapshot.
    RankMetrics summary() const;

    nlohmann::json perThreadJson() const;

private:
    std::vector<ThreadMetrics> perThread_;
    RankMetrics rank_;
};

} // namespace dc
