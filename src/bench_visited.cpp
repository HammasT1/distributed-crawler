// Micro-benchmark: visited-set implementations under concurrent inserts.
//
// Compares a single global lock (ShardedHashSet with 1 shard), lock striping
// (64 shards) and the lock-free Bloom filter, for 1..8 OpenMP threads.
// Each key is inserted twice (once "new", once "duplicate"), like a crawler
// seeing popular URLs repeatedly. Prints CSV:
//   impl,threads,keys,seconds,mops,memory_bytes,false_negatives_or_dups
//
// usage: bench_visited [keys=500000] [csv-path]
#include "concurrency/BloomFilter.hpp"
#include "concurrency/ShardedHashSet.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <omp.h>
#include <string>
#include <vector>

using namespace dc;

int main(int argc, char** argv) {
    const long keys = argc > 1 ? std::stol(argv[1]) : 500000;
    const std::string csvPath = argc > 2 ? argv[2] : "";

    std::vector<std::string> urls;
    urls.reserve(static_cast<std::size_t>(keys));
    for (long i = 0; i < keys; ++i)
        urls.push_back("http://site" + std::to_string(i % 97) + ".example.com/section/" +
                       std::to_string(i / 97) + "/page.html");

    struct Impl {
        const char* name;
        std::function<std::unique_ptr<IVisitedSet>()> make;
    };
    const std::vector<Impl> impls = {
        {"global-lock", [] { return std::make_unique<ShardedHashSet>(1); }},
        {"sharded-64", [] { return std::make_unique<ShardedHashSet>(64); }},
        {"bloom-1e-3", [keys] { return std::make_unique<BloomFilter>(static_cast<std::size_t>(keys), 0.001); }},
    };

    std::string csv = "impl,threads,keys,seconds,mops,memory_bytes,new_reported\n";
    std::printf("%-12s %7s %10s %9s %12s %12s\n", "impl", "threads", "seconds", "Mops/s", "memory_MB", "new");
    omp_set_dynamic(0);
    for (const auto& impl : impls) {
        for (int threads : {1, 2, 4, 8}) {
            auto set = impl.make();
            const auto t0 = std::chrono::steady_clock::now();
            // 2*keys operations: each key once in each half, so the second half
            // inserts are duplicates. schedule(static) gives every thread an
            // equal contiguous slice -> the measured cost is pure set contention.
#pragma omp parallel for num_threads(threads) schedule(static) default(none) shared(urls, set, keys)
            for (long op = 0; op < 2 * keys; ++op)
                set->insert(urls[static_cast<std::size_t>(op % keys)]);
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const long fresh = static_cast<long>(set->size()); // keys reported as new
            const double mops = 2.0 * static_cast<double>(keys) / secs / 1e6;
            std::printf("%-12s %7d %10.3f %9.2f %12.2f %12ld\n", impl.name, threads, secs, mops,
                        static_cast<double>(set->memoryBytes()) / 1e6, fresh);
            csv += std::string(impl.name) + "," + std::to_string(threads) + "," + std::to_string(keys) +
                   "," + std::to_string(secs) + "," + std::to_string(mops) + "," +
                   std::to_string(set->memoryBytes()) + "," + std::to_string(fresh) + "\n";
        }
    }
    if (!csvPath.empty()) std::ofstream(csvPath) << csv;
    return 0;
}
