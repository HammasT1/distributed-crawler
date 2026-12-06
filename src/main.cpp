// Distributed Web Crawler - entry point.
//
//   sequential : 1 process , 1 thread      ./crawler --mode sequential ...
//   openmp     : 1 process , N threads     ./crawler --mode openmp --threads 8 ...
//   mpi        : P processes, 1 thread     mpirun -np 4 ./crawler --mode mpi ...
//   hybrid     : P processes, N threads    mpirun -np 4 ./crawler --mode hybrid --threads 4 ...
//
// All four modes run the same code path (DistributedCrawler + CrawlerNode);
// they differ only in the number of ranks and threads.
#include "core/ComponentFactory.hpp"
#include "core/Coordinator.hpp"
#include "core/CrawlerNode.hpp"
#include "core/DistributedCrawler.hpp"
#include "io/Logger.hpp"
#include "mpi/MpiCommunicator.hpp"
#include "mpi/MpiContext.hpp"
#include "net/CurlFetcher.hpp"

#include <iostream>
#include <omp.h>

int main(int argc, char** argv) {
    using namespace dc;
    std::unique_ptr<MpiContext> mpi;
    try {
        mpi = std::make_unique<MpiContext>(&argc, &argv);
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << '\n';
        return 1;
    }

    try {
        MpiCommunicator comm(*mpi);
        Coordinator coordinator(comm);

        int exitCode = 0;
        const auto cfg = coordinator.loadConfig(argc, argv, exitCode);
        if (!cfg) return exitCode; // ~MpiContext finalises MPI on every rank

        omp_set_dynamic(0); // exactly --threads threads per rank, not "up to"
        Logger::instance().init(mpi->rank(), parseLogLevel(cfg->logLevel), cfg->outputDir,
                                /*echoInfo=*/mpi->isRoot());
        DC_INFO("rank " << mpi->rank() << "/" << mpi->size() << " up, mode=" << toString(cfg->mode)
                        << " threads=" << cfg->threads << " fetcher=" << toString(cfg->fetcher)
                        << " visited=" << toString(cfg->visited));

        const CurlGlobal curl; // before any thread is started

        CrawlerNode node(*cfg, mpi->rank(), mpi->size(),
                         {ComponentFactory::makeFetcher(*cfg), ComponentFactory::makeExtractor(*cfg),
                          ComponentFactory::makeVisitedSet(*cfg)});

        DistributedCrawler crawler(*cfg, comm, node);
        const double elapsed = crawler.run(coordinator.seedOutboxes(*cfg));
        coordinator.finish(*cfg, node, elapsed);
    } catch (const std::exception& e) {
        std::cerr << "fatal (rank " << mpi->rank() << "): " << e.what() << '\n';
        // Other ranks may be blocked in a collective: tear the whole job down.
        if (mpi->size() > 1) MpiContext::abort(1);
        return 1;
    }
    return 0;
}
