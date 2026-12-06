#pragma once
#include "core/Config.hpp"
#include "core/Url.hpp"

#include <string>

namespace dc {

/// Maps a URL to the MPI rank that "owns" it (is responsible for crawling it).
///
/// Domain partitioning (default): owner = FNV1a(domain) % P.
///   + every page of a domain is crawled by ONE rank, so per-domain politeness
///     (rate limit, robots.txt cache) needs no cross-rank coordination;
///   + the owner's visited set is authoritative: no global dedup needed;
///   + same-domain links (the majority on real sites) need no communication.
///   - load imbalance when domain sizes are skewed (one huge site -> one rank).
///
/// URL partitioning: owner = FNV1a(url) % P.
///   + near-perfect load balance;
///   - most links cross ranks (more communication) and politeness for a
///     domain is split across ranks (each rank enforces its own delay).
class Partitioner {
public:
    Partitioner(int numRanks, PartitionKind kind);

    int owner(const Url& url) const;
    int ownerOfKey(const std::string& key) const;
    int numRanks() const noexcept { return numRanks_; }
    PartitionKind kind() const noexcept { return kind_; }

private:
    int           numRanks_;
    PartitionKind kind_;
};

} // namespace dc
