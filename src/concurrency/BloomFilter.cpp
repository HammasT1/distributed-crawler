#include "concurrency/BloomFilter.hpp"

#include "core/Hash.hpp"

#include <algorithm>
#include <cmath>

namespace dc {

BloomFilter::BloomFilter(std::size_t expectedItems, double falsePositiveRate) {
    const double n = static_cast<double>(std::max<std::size_t>(expectedItems, 1));
    const double p = std::clamp(falsePositiveRate, 1e-9, 0.5);
    const double ln2 = std::log(2.0);
    const double m = std::ceil(-n * std::log(p) / (ln2 * ln2));
    numBits_ = std::max<std::size_t>(64, static_cast<std::size_t>(m));
    numWords_ = (numBits_ + 63) / 64;
    numBits_ = numWords_ * 64;
    numHashes_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::lround(static_cast<double>(numBits_) / n * ln2)));
    words_ = std::make_unique<std::atomic<std::uint64_t>[]>(numWords_);
    // In C++17 a default-constructed std::atomic is uninitialised -> zero explicitly.
    for (std::size_t i = 0; i < numWords_; ++i) words_[i].store(0, std::memory_order_relaxed);
}

bool BloomFilter::insert(std::string_view key) {
    const std::uint64_t h1 = fnv1a64(key);
    const std::uint64_t h2 = mix64(h1) | 1; // odd => cycles through all positions
    bool anyNew = false;
    for (std::size_t i = 0; i < numHashes_; ++i) {
        const std::uint64_t bit = (h1 + i * h2) % numBits_;
        const std::uint64_t mask = 1ULL << (bit & 63);
        // Atomic RMW: returns the previous word, so we know if *we* flipped the bit.
        const std::uint64_t old = words_[bit >> 6].fetch_or(mask, std::memory_order_relaxed);
        if ((old & mask) == 0) anyNew = true;
    }
    if (anyNew) inserted_.fetch_add(1, std::memory_order_relaxed);
    return anyNew;
}

bool BloomFilter::contains(std::string_view key) const {
    const std::uint64_t h1 = fnv1a64(key);
    const std::uint64_t h2 = mix64(h1) | 1;
    for (std::size_t i = 0; i < numHashes_; ++i) {
        const std::uint64_t bit = (h1 + i * h2) % numBits_;
        if ((words_[bit >> 6].load(std::memory_order_relaxed) & (1ULL << (bit & 63))) == 0)
            return false;
    }
    return true;
}

double BloomFilter::estimatedFalsePositiveRate() const {
    const double k = static_cast<double>(numHashes_);
    const double n = static_cast<double>(size());
    const double m = static_cast<double>(numBits_);
    return std::pow(1.0 - std::exp(-k * n / m), k);
}

} // namespace dc
