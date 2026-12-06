#pragma once
#include "concurrency/IVisitedSet.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>

namespace dc {

/// Exact, thread-safe visited set using lock striping.
///
/// WHY sharding: a single std::mutex around one unordered_set serialises
/// every insert of every thread -> heavy lock contention as threads grow.
/// We split the set into N independent shards, each with its own mutex, and
/// route a key to shard hash(key) % N. Two threads only contend if their
/// keys fall into the same shard (probability ~1/N), so throughput scales.
///
/// WHY alignas(64): each Shard starts on its own cache line, so locking shard
/// i does not invalidate the cache line holding shard i+1's mutex
/// ("false sharing").
class ShardedHashSet final : public IVisitedSet {
public:
    explicit ShardedHashSet(std::size_t shards = 64);

    bool insert(std::string_view key) override;
    bool contains(std::string_view key) const override;
    std::size_t size() const override;
    std::size_t memoryBytes() const override;
    std::string name() const override { return "sharded(" + std::to_string(numShards_) + ")"; }

    std::size_t shardCount() const noexcept { return numShards_; }

private:
    struct alignas(64) Shard {
        mutable std::mutex              mutex;
        std::unordered_set<std::string> set;
        std::size_t                     keyBytes = 0;
    };
    Shard& shardFor(std::string_view key) const;

    std::size_t              numShards_;
    std::unique_ptr<Shard[]> shards_;
};

} // namespace dc
