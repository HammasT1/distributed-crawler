#pragma once
#include <cstdint>
#include <string_view>

namespace dc {

/// 64-bit FNV-1a hash.
///
/// WHY not std::hash: std::hash<std::string> is only required to be stable
/// within one execution of one program. URL ownership must be computed
/// identically by every MPI rank (possibly on different machines/binaries),
/// so we need a hash whose value is fully specified -> FNV-1a.
constexpr std::uint64_t fnv1a64(std::string_view s,
                                std::uint64_t seed = 0xcbf29ce484222325ULL) noexcept {
    std::uint64_t h = seed;
    for (char c : s) {
        h ^= static_cast<std::uint8_t>(c);
        h *= 0x100000001b3ULL;
    }
    return h;
}

/// Finaliser from SplitMix64: spreads the bits of an already-computed hash.
/// Used to derive a second independent hash (Bloom filter double hashing)
/// and to pick shards from the high bits.
constexpr std::uint64_t mix64(std::uint64_t x) noexcept {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27; x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

} // namespace dc
