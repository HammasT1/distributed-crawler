#pragma once
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace dc {

/// A URL waiting to be crawled.
struct UrlItem {
    std::string url;   ///< normalised absolute URL
    int         depth = 0;
};

/// Thread-safe BFS frontier shared by the OpenMP team of one rank.
///
/// Ordering: one FIFO per depth level; pop() always serves the shallowest
/// non-empty level, so the crawl is breadth-first even when URLs received
/// from other ranks arrive out of order.
///
/// Termination inside a round (the classic "work-queue" problem): a thread
/// finding the queue empty must NOT simply exit, because another thread that
/// is still processing a page may be about to push new links. So we track
/// `active_` = number of items handed out but not yet finished:
///   * pop() blocks while (queue empty AND active_ > 0);
///   * pop() returns nullopt when (queue empty AND active_ == 0) -> no work
///     can ever appear again this round, or when the round budget is used up;
///   * a worker MUST push its discovered links BEFORE calling taskDone(),
///     otherwise others could observe "empty & idle" and quit too early.
class Frontier {
public:
    static constexpr std::size_t kUnlimited = std::numeric_limits<std::size_t>::max();

    void push(UrlItem item);
    void pushMany(std::vector<UrlItem> items);

    /// Start a new round: at most `budget` items will be handed out.
    void beginRound(std::size_t budget = kUnlimited);

    /// Blocking pop (see class comment). Returns nullopt when the round is over.
    std::optional<UrlItem> pop();

    /// Mark one popped item as fully processed.
    void taskDone();

    /// Wake everybody and make pop() return nullopt (e.g. page limit reached).
    void stop();

    std::size_t size() const;
    bool        empty() const { return size() == 0; }

private:
    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    std::vector<std::deque<UrlItem>> levels_;
    std::size_t count_      = 0;
    std::size_t active_     = 0;
    std::size_t budgetLeft_ = kUnlimited;
    std::size_t minLevel_   = 0;   ///< lowest level that may be non-empty
    bool        stopped_    = false;
};

} // namespace dc
