#include "concurrency/ShardedHashSet.hpp"

#include "core/Hash.hpp"

namespace dc {

ShardedHashSet::ShardedHashSet(std::size_t shards)
    : numShards_(shards == 0 ? 1 : shards), shards_(std::make_unique<Shard[]>(numShards_)) {}

ShardedHashSet::Shard& ShardedHashSet::shardFor(std::string_view key) const {
    // mix64 so that the shard index uses well-distributed bits (the
    // unordered_set itself uses std::hash on the low bits; independent bits avoid
    // all keys of one shard clustering into the same buckets).
    return shards_[mix64(fnv1a64(key)) % numShards_];
}

bool ShardedHashSet::insert(std::string_view key) {
    Shard& s = shardFor(key);
    std::lock_guard<std::mutex> lock(s.mutex); // only this shard is locked
    // test-and-insert under ONE lock acquisition: checking contains() and then
    // inserting in two separate critical sections would be a race (two threads
    // could both see "absent" and both crawl the URL).
    const bool inserted = s.set.emplace(key).second;
    if (inserted) s.keyBytes += key.size();
    return inserted;
}

bool ShardedHashSet::contains(std::string_view key) const {
    Shard& s = shardFor(key);
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.set.find(std::string(key)) != s.set.end();
}

std::size_t ShardedHashSet::size() const {
    std::size_t n = 0;
    for (std::size_t i = 0; i < numShards_; ++i) {
        std::lock_guard<std::mutex> lock(shards_[i].mutex);
        n += shards_[i].set.size();
    }
    return n;
}

std::size_t ShardedHashSet::memoryBytes() const {
    // Estimate for libstdc++: each node = next ptr + cached hash + std::string
    // (32 B, SSO up to 15 chars) + heap buffer for longer keys; plus bucket array.
    std::size_t bytes = numShards_ * sizeof(Shard);
    for (std::size_t i = 0; i < numShards_; ++i) {
        std::lock_guard<std::mutex> lock(shards_[i].mutex);
        const auto& s = shards_[i];
        bytes += s.set.size() * (sizeof(void*) + sizeof(std::size_t) + sizeof(std::string));
        bytes += s.keyBytes; // keys > 15 chars live on the heap (URLs almost always are)
        bytes += s.set.bucket_count() * sizeof(void*);
    }
    return bytes;
}

} // namespace dc
