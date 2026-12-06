#pragma once
#include "core/Config.hpp"
#include "core/CrawlerNode.hpp"
#include "mpi/MpiCommunicator.hpp"

#include <optional>

namespace dc {

/// Rank-0 responsibilities. All methods are COLLECTIVE (every rank must call
/// them in the same order) because they wrap MPI collectives; the "root-only"
/// work (parsing config, printing, merging files) happens inside on rank 0.
class Coordinator {
public:
    explicit Coordinator(MpiCommunicator& comm) : comm_(comm) {}

    /// Rank 0 parses argv/JSON and validates; the result (or an error) is
    /// broadcast as JSON text (MPI_Bcast) so every rank runs with identical
    /// settings even if argv differed. Returns nullopt if the program should
    /// exit; `exitCode` tells with which status (0 for --help).
    std::optional<Config> loadConfig(int argc, char** argv, int& exitCode);

    /// Rank 0 normalises seed URLs and routes each to its owner; seeds travel
    /// through the same Alltoallv exchange as every other URL ("round 0").
    Outboxes seedOutboxes(const Config& cfg) const;

    /// Gather per-rank metrics (MPI_Gather), compute totals (MPI_Reduce),
    /// merge result files and write summary.json + print a report (rank 0).
    void finish(const Config& cfg, CrawlerNode& node, double elapsedSec);

private:
    MpiCommunicator& comm_;
};

} // namespace dc
