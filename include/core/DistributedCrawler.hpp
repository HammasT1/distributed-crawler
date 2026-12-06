#pragma once
#include "core/Config.hpp"
#include "core/CrawlerNode.hpp"
#include "mpi/MpiCommunicator.hpp"

namespace dc {

/// The Bulk-Synchronous-Parallel (BSP) round loop executed by EVERY rank.
///
///   round 0:  exchange(seeds)                       -> owners enqueue seeds
///   repeat:   allreduce(pending, pages)             -> global termination test
///             crawlRound(budget)   [OpenMP team]    -> local computation
///             exchange(outboxes)   [Alltoall(v)]    -> communication
///
/// Termination detection: after exchange() returns, no URL is "in flight"
/// (the collective delivered everything), so the global sum of frontier
/// sizes is exactly the amount of remaining work. If it is 0, every rank sees
/// the same 0 from MPI_Allreduce and all ranks leave the loop in the same
/// iteration - no rank can be left waiting in a collective (no deadlock).
class DistributedCrawler {
public:
    DistributedCrawler(const Config& cfg, MpiCommunicator& comm, CrawlerNode& node)
        : cfg_(cfg), comm_(comm), node_(node) {}

    /// Runs the crawl; returns wall-clock seconds (identical on all ranks).
    double run(const Outboxes& seeds);

private:
    void exchangeAndAccept(const Outboxes& out);

    const Config&    cfg_;
    MpiCommunicator& comm_;
    CrawlerNode&     node_;
};

} // namespace dc
