#include "core/DistributedCrawler.hpp"

#include "io/Logger.hpp"

#include <algorithm>

namespace dc {

void DistributedCrawler::exchangeAndAccept(const Outboxes& out) {
    ExchangeStats st;
    std::vector<UrlItem> received = comm_.exchange(out, st);
    RankMetrics& rm = node_.metrics().rank();
    rm.urlsSent += static_cast<double>(st.urlsSent);
    rm.urlsReceived += static_cast<double>(st.urlsReceived);
    rm.bytesSent += static_cast<double>(st.bytesSent);
    rm.bytesReceived += static_cast<double>(st.bytesReceived);
    rm.messagesSent += static_cast<double>(st.messagesSent);
    rm.syncWaitMs += st.syncMs;
    rm.commMs += st.transferMs;
    // Owner-side deduplication: the owner's visited set decides.
    node_.accept(std::move(received));
}

double DistributedCrawler::run(const Outboxes& seeds) {
    const auto P = static_cast<std::size_t>(comm_.size());
    comm_.barrier(); // start the clock together
    const double t0 = MpiCommunicator::wtime();

    exchangeAndAccept(seeds); // round 0: deliver seeds to their owners

    for (;;) {
        // ---- global termination / page-limit check (one Allreduce, 2 values)
        const double s0 = MpiCommunicator::wtime();
        const auto g = comm_.allreduceSum({static_cast<long long>(node_.pending()),
                                           static_cast<long long>(node_.pagesCrawled())});
        node_.metrics().rank().syncWaitMs += (MpiCommunicator::wtime() - s0) * 1000.0;
        const auto globalPending = static_cast<std::size_t>(g[0]);
        const auto globalPages = static_cast<std::size_t>(g[1]);
        if (globalPending == 0 || globalPages >= cfg_.maxPages) break;

        // ---- page budget for this round
        // Remaining global budget split evenly (rounded up) so that P ranks
        // together overshoot max_pages by at most P-1 pages.
        const std::size_t remaining = cfg_.maxPages - globalPages;
        std::size_t budget = (remaining + P - 1) / P;
        // With >1 rank we cap the round length so URLs discovered for other
        // ranks are shipped regularly (otherwise those ranks sit idle). With
        // one rank there is nobody to talk to, so no artificial round breaks.
        if (P > 1 && cfg_.pagesPerRound > 0) budget = std::min(budget, cfg_.pagesPerRound);

        Outboxes out = node_.crawlRound(budget); // local OpenMP crawl
        exchangeAndAccept(out);                   // MPI communication
        DC_DEBUG("round " << node_.metrics().rank().rounds << ": crawled=" << node_.pagesCrawled()
                          << " pending=" << node_.pending() << " global_pending=" << globalPending);
    }
    // All ranks agree on the run time of the slowest rank.
    return comm_.allreduceMax(MpiCommunicator::wtime() - t0);
}

} // namespace dc
