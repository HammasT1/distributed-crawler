#pragma once
#include "concurrency/IVisitedSet.hpp"

#include <atomic>
#include <cstdint>
#include <memory>

namespace dc {

/// Lock-free probabilistic visited set.
///
/// m bits and k hash functions are sized from the expected number of keys n
/// and target false-positive rate p:   m = -n ln p / (ln 2)^2,  k = (m/n) ln 2.
/// The k bit positions come from double hashing: h_i = h1 + i*h2.
///
/// Concurrency: bits live in std::atomic<uint64_t> words; insert() sets bits
/// with fetch_or, which is a single atomic read-modify-write - NO locks at
/// all. insert() reports "new" if any of its bits was previously 0.
/// memory_order_relaxed is enough because the filter does not publish any
/// other data; we only need each bit update itself to be atomic.
///
/// Trade-offs vs ShardedHashSet (see REPORT.md):
///  + constant, tiny memory (~1.44*log2(1/p) bits/key, ~14 bits at p=0.001)
///  + no locks
///  - false positives: an unseen URL may be reported as seen -> page skipped
///  - two threads inserting the SAME new key at the same instant may both get
///    "new" (each sets a different bit first) -> rare duplicate fetch
///  - cannot enumerate or delete keys.
class BloomFilter final : public IVisitedSet {
public:
    BloomFilter(std::size_t expectedItems, double falsePositiveRate);

    bool insert(std::string_view key) override;
    bool contains(std::string_view key) const override;
    std::size_t size() const override { return inserted_.load(std::memory_order_relaxed); }
    std::size_t memoryBytes() const override { return numWords_ * sizeof(std::uint64_t); }
    std::string name() const override { return "bloom"; }

    std::size_t bitCount() const noexcept { return numBits_; }
    std::size_t hashCount() const noexcept { return numHashes_; }
    /// Theoretical FP probability at the current fill: (1 - e^{-kn/m})^k.
    double estimatedFalsePositiveRate() const;

private:
    std::size_t numBits_;
    std::size_t numWords_;
    std::size_t numHashes_;
    std::unique_ptr<std::atomic<std::uint64_t>[]> words_;
    std::atomic<std::size_t> inserted_{0};
};

} // namespace dc
