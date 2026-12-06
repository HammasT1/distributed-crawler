#include "concurrency/BloomFilter.hpp"
#include "concurrency/Frontier.hpp"
#include "concurrency/ShardedHashSet.hpp"
#include "core/CrawlerNode.hpp"
#include "net/MockFetcher.hpp"
#include "parse/GumboLinkExtractor.hpp"

#include <atomic>
#include <filesystem>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

using namespace dc;

// ------------------------------------------------------------ ShardedHashSet
TEST(ShardedHashSet, BasicSemantics) {
    ShardedHashSet s(8);
    EXPECT_TRUE(s.insert("a"));
    EXPECT_FALSE(s.insert("a"));
    EXPECT_TRUE(s.contains("a"));
    EXPECT_FALSE(s.contains("b"));
    EXPECT_EQ(s.size(), 1u);
    EXPECT_GT(s.memoryBytes(), 0u);
}

// The key property: with T threads racing to insert the SAME keys, every
// key is reported "new" to exactly one thread - so every URL is crawled once.
TEST(ShardedHashSet, ConcurrentInsertsExactlyOnce) {
    for (std::size_t shards : {1u, 64u}) {
        ShardedHashSet s(shards);
        constexpr int kThreads = 8, kKeys = 20000;
        std::atomic<int> wins{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < kThreads; ++t)
            ts.emplace_back([&, t] {
                int mine = 0;
                for (int i = 0; i < kKeys; ++i) {
                    // every thread inserts all keys, in a different order
                    const int k = (i * 7919 + t * 104729) % kKeys;
                    if (s.insert("http://x.com/page" + std::to_string(k))) ++mine;
                }
                wins += mine;
            });
        for (auto& th : ts) th.join();
        EXPECT_EQ(wins.load(), kKeys) << "shards=" << shards;
        EXPECT_EQ(s.size(), static_cast<std::size_t>(kKeys));
    }
}

// ------------------------------------------------------------ BloomFilter
TEST(BloomFilter, NoFalseNegativesAndBoundedFalsePositives) {
    constexpr int n = 50000;
    BloomFilter bf(n, 0.01);
    for (int i = 0; i < n; ++i) bf.insert("in-" + std::to_string(i));
    for (int i = 0; i < n; ++i) ASSERT_TRUE(bf.contains("in-" + std::to_string(i)));
    int fp = 0;
    for (int i = 0; i < n; ++i) fp += bf.contains("out-" + std::to_string(i)) ? 1 : 0;
    const double rate = static_cast<double>(fp) / n;
    EXPECT_LT(rate, 0.02); // target 1%, allow slack
    EXPECT_GT(bf.hashCount(), 1u);
}

TEST(BloomFilter, SmallerThanExactSet) {
    constexpr int n = 20000;
    BloomFilter bf(n, 0.001);
    ShardedHashSet hs(64);
    for (int i = 0; i < n; ++i) {
        const std::string k = "http://example.com/some/long/path/page" + std::to_string(i) + ".html";
        bf.insert(k);
        hs.insert(k);
    }
    EXPECT_LT(bf.memoryBytes() * 10, hs.memoryBytes()); // >10x smaller
}

TEST(BloomFilter, ConcurrentInsertsLoseNothing) {
    constexpr int kThreads = 8, kPer = 5000;
    BloomFilter bf(kThreads * kPer, 0.001);
    std::vector<std::thread> ts;
    for (int t = 0; t < kThreads; ++t)
        ts.emplace_back([&, t] {
            for (int i = 0; i < kPer; ++i) bf.insert(std::to_string(t) + ":" + std::to_string(i));
        });
    for (auto& th : ts) th.join();
    // fetch_or never loses a bit, so no false negatives even under contention.
    for (int t = 0; t < kThreads; ++t)
        for (int i = 0; i < kPer; ++i)
            ASSERT_TRUE(bf.contains(std::to_string(t) + ":" + std::to_string(i)));
}

// ------------------------------------------------------------ Frontier
// Workers that generate new work while others wait: the team must process
// every item and then ALL threads must terminate (no deadlock, no early exit).
TEST(Frontier, WorkersTerminateOnlyWhenAllWorkIsDone) {
    Frontier f;
    f.push({"root", 0});
    f.beginRound();
    std::atomic<int> processed{0};
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t)
        ts.emplace_back([&] {
            while (auto item = f.pop()) {
                // each item at depth < 10 spawns two children: 2^11 - 1 items total
                if (item->depth < 10) {
                    f.push({item->url + "L", item->depth + 1});
                    f.push({item->url + "R", item->depth + 1});
                }
                std::this_thread::yield();
                ++processed;
                f.taskDone();
            }
        });
    for (auto& th : ts) th.join();
    EXPECT_EQ(processed.load(), 2047);
    EXPECT_TRUE(f.empty());
}

TEST(Frontier, BudgetIsRespectedAcrossThreads) {
    Frontier f;
    for (int i = 0; i < 1000; ++i) f.push({std::to_string(i), 0});
    f.beginRound(100);
    std::atomic<int> processed{0};
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t)
        ts.emplace_back([&] {
            while (auto item = f.pop()) {
                ++processed;
                f.taskDone();
            }
        });
    for (auto& th : ts) th.join();
    EXPECT_EQ(processed.load(), 100);
    EXPECT_EQ(f.size(), 900u);
}

TEST(Frontier, StopReleasesWaiters) {
    Frontier f;
    f.push({"a", 0});
    f.beginRound();
    auto item = f.pop(); // holds one active item, so others will block
    std::thread waiter([&] { EXPECT_FALSE(f.pop()); });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    f.stop();
    waiter.join();
    f.taskDone();
}

// ------------------------------------------------------------ parallel crawl
namespace {
RankMetrics crawlMock(int threads, VisitedKind vk) {
    Config c;
    c.threads = threads;
    c.mode = threads > 1 ? Mode::OpenMP : Mode::Sequential;
    c.fetcher = FetcherKind::Mock;
    c.mockPages = 400;
    c.mockDomains = 5;
    c.mockLinks = 8;
    c.mockLatencyMinMs = 0;
    c.mockLatencyMaxMs = 2;
    c.maxDepth = 100;
    c.writeResults = false;
    c.outputDir = (std::filesystem::temp_directory_path() / "dc_test_out").string();
    CrawlerNode::Components parts;
    parts.fetcher = std::make_unique<MockFetcher>(c.mockPages, c.mockDomains, c.mockLinks,
                                                  c.mockLatencyMinMs, c.mockLatencyMaxMs);
    parts.extractor = std::make_unique<GumboLinkExtractor>();
    if (vk == VisitedKind::Bloom)
        parts.visited = std::make_unique<BloomFilter>(100000, 0.0001);
    else
        parts.visited = std::make_unique<ShardedHashSet>(64);
    CrawlerNode node(c, 0, 1, std::move(parts));
    node.accept({{"http://mock0.test/p0.html", 0}});
    while (node.pending() > 0) node.crawlRound(Frontier::kUnlimited);
    return node.summary();
}
} // namespace

TEST(ParallelCrawl, SameResultForAnyThreadCount) {
    const RankMetrics seq = crawlMock(1, VisitedKind::Sharded);
    for (int t : {2, 4, 8}) {
        const RankMetrics par = crawlMock(t, VisitedKind::Sharded);
        EXPECT_EQ(par.pages, seq.pages) << t << " threads";
        EXPECT_EQ(par.pagesOk, 400) << t << " threads";
        EXPECT_EQ(par.robotsBlocked, seq.robotsBlocked);
        EXPECT_EQ(par.threads, t);
    }
}

TEST(ParallelCrawl, BloomFilterVisitedSetWorks) {
    const RankMetrics r = crawlMock(4, VisitedKind::Bloom);
    EXPECT_EQ(r.pagesOk, 400); // FP rate 1e-4 at this fill: losing a page is very unlikely
}
