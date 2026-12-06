#include "mpi/Partitioner.hpp"

#include "core/Hash.hpp"

#include <stdexcept>

namespace dc {

Partitioner::Partitioner(int numRanks, PartitionKind kind) : numRanks_(numRanks), kind_(kind) {
    if (numRanks < 1) throw std::invalid_argument("Partitioner: numRanks must be >= 1");
}

int Partitioner::ownerOfKey(const std::string& key) const {
    // mix64 on top of FNV improves the distribution of the low bits used by '%'.
    return static_cast<int>(mix64(fnv1a64(key)) % static_cast<std::uint64_t>(numRanks_));
}

int Partitioner::owner(const Url& url) const {
    return ownerOfKey(kind_ == PartitionKind::Domain ? url.domain() : url.toString());
}

} // namespace dc
