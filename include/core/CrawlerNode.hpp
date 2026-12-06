#pragma once
#include "concurrency/Frontier.hpp"
#include "concurrency/IVisitedSet.hpp"
#include "core/Config.hpp"
#include "core/Metrics.hpp"
#include "core/UrlNormalizer.hpp"
#include "io/ResultWriter.hpp"
#include "mpi/Partitioner.hpp"
#include "net/DomainRateLimiter.hpp"
#include "net/IFetcher.hpp"
#include "net/RobotsCache.hpp"
#include "parse/ILinkExtractor.hpp"

#include <memory>
#include <vector>

namespace dc {

/// outboxes[r] = URLs discovered here that are owned by rank r.
using Outboxes = std::vector<std::vector<UrlItem>>;

/// The crawl engine of ONE rank. Owns the local frontier, visited set,
/// politeness state and result writer. Knows nothing about MPI: it consumes
/// URLs it owns (accept) and produces URLs for other ranks (crawlRound's
/// return value). The MPI round loop lives in DistributedCrawler.
class CrawlerNode {
public:
    struct Components {
        std::unique_ptr<IFetcher>       fetcher;
        std::unique_ptr<ILinkExtractor> extractor;
        std::unique_ptr<IVisitedSet>    visited;
    };

    CrawlerNode(const Config& config, int rank, int numRanks, Components parts);
    ~CrawlerNode();

    /// Take URLs owned by this rank (seeds or batches received from other
    /// ranks), deduplicate them against the visited set and enqueue new ones.
    /// Returns how many were enqueued.
    std::size_t accept(std::vector<UrlItem> items);

    /// One local crawl phase: process up to `budget` URLs from the frontier.
    /// Returns the URLs that belong to other ranks, grouped by destination.
    Outboxes crawlRound(std::size_t budget);

    /// Stop the current round as soon as possible (thread-safe).
    void requestStop() { frontier_.stop(); }

    std::size_t pending() const { return frontier_.size(); }
    std::uint64_t pagesCrawled() const;

    Metrics&       metrics() noexcept { return metrics_; }
    const Metrics& metrics() const noexcept { return metrics_; }
    RankMetrics    summary() const;
    IVisitedSet&   visited() noexcept { return *visited_; }
    ResultWriter&  writer() noexcept { return writer_; }
    int rank() const noexcept { return rank_; }

private:
    /// Fetch + parse + route one URL. Called by worker thread `tid`.
    void processUrl(const UrlItem& item, int tid, Outboxes& outbox);
    bool inScope(const Url& url) const;

    Config                          config_;
    int                             rank_;
    int                             numRanks_;
    int                             threads_;
    std::unique_ptr<IFetcher>       fetcher_;
    std::unique_ptr<ILinkExtractor> extractor_;
    std::unique_ptr<IVisitedSet>    visited_;
    std::unique_ptr<IVisitedSet>    sentCache_;   ///< URLs already sent to other ranks
    UrlNormalizer                   normalizer_;
    Partitioner                     partitioner_;
    RobotsCache                     robots_;
    DomainRateLimiter               rateLimiter_;
    Frontier                        frontier_;
    Metrics                         metrics_;
    ResultWriter                    writer_;
};

} // namespace dc
