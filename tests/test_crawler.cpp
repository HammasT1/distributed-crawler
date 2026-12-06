#include "concurrency/ShardedHashSet.hpp"
#include "core/CrawlerNode.hpp"
#include "net/DomainRateLimiter.hpp"
#include "net/MockFetcher.hpp"
#include "parse/GumboLinkExtractor.hpp"

#include <chrono>
#include <filesystem>
#include <gtest/gtest.h>

using namespace dc;

namespace {
Config mockConfig(int threads = 1) {
    Config c;
    c.mode = threads > 1 ? Mode::OpenMP : Mode::Sequential;
    c.threads = threads;
    c.fetcher = FetcherKind::Mock;
    c.mockPages = 300;
    c.mockDomains = 6;
    c.mockLinks = 6;
    c.maxDepth = 50;
    c.maxPages = 100000;
    c.seeds = {"http://mock0.test/p0.html"};
    c.writeResults = false;
    c.outputDir = (std::filesystem::temp_directory_path() / "dc_test_out").string();
    return c;
}

std::unique_ptr<CrawlerNode> makeNode(const Config& c, int rank = 0, int ranks = 1) {
    CrawlerNode::Components parts;
    parts.fetcher = std::make_unique<MockFetcher>(c.mockPages, c.mockDomains, c.mockLinks,
                                                  c.mockLatencyMinMs, c.mockLatencyMaxMs);
    parts.extractor = std::make_unique<GumboLinkExtractor>();
    parts.visited = std::make_unique<ShardedHashSet>(16);
    return std::make_unique<CrawlerNode>(c, rank, ranks, std::move(parts));
}

void crawlToCompletion(CrawlerNode& node) {
    while (node.pending() > 0) node.crawlRound(Frontier::kUnlimited);
}
} // namespace

TEST(CrawlerNode, SequentialCrawlFindsEveryPage) {
    const Config c = mockConfig();
    auto node = makeNode(c);
    node->accept({{c.seeds[0], 0}});
    crawlToCompletion(*node);
    const RankMetrics m = node->summary();
    EXPECT_EQ(m.pagesOk, 300);            // every page reachable via the binary tree
    EXPECT_EQ(m.robotsBlocked, 30);       // i % 10 == 0 -> /private/ link
    EXPECT_EQ(m.nonHtml, 24);             // i % 13 == 0 -> .pdf link
    EXPECT_EQ(m.errors, 11);              // i % 29 == 0 -> 404
    EXPECT_EQ(m.pages, m.pagesOk + m.robotsBlocked + m.nonHtml + m.errors);
}

TEST(CrawlerNode, RespectsMaxDepth) {
    Config c = mockConfig();
    c.maxDepth = 0;
    auto node = makeNode(c);
    node->accept({{c.seeds[0], 0}});
    crawlToCompletion(*node);
    EXPECT_EQ(node->summary().pages, 1);
}

TEST(CrawlerNode, RespectsAllowedDomains) {
    Config c = mockConfig();
    c.allowedDomains = {"mock0.test"};
    auto node = makeNode(c);
    node->accept({{c.seeds[0], 0}});
    crawlToCompletion(*node);
    const RankMetrics m = node->summary();
    EXPECT_GT(m.pagesOk, 0);
    EXPECT_LE(m.pagesOk, 50); // only pages with i % 6 == 0
}

TEST(CrawlerNode, RoundBudgetLimitsPages) {
    const Config c = mockConfig();
    auto node = makeNode(c);
    node->accept({{c.seeds[0], 0}});
    node->crawlRound(25);
    EXPECT_EQ(node->pagesCrawled(), 25u);
    EXPECT_GT(node->pending(), 0u);
}

TEST(CrawlerNode, DuplicateSeedsAcceptedOnce) {
    const Config c = mockConfig();
    auto node = makeNode(c);
    EXPECT_EQ(node->accept({{"http://mock0.test/p0.html", 0}, {"HTTP://MOCK0.test:80/p0.html#x", 0}}), 1u);
}

TEST(Frontier, BreadthFirstOrder) {
    Frontier f;
    f.push({"d2", 2});
    f.push({"d0", 0});
    f.push({"d1", 1});
    f.beginRound();
    EXPECT_EQ(f.pop()->url, "d0");
    f.taskDone();
    EXPECT_EQ(f.pop()->url, "d1");
    f.taskDone();
    EXPECT_EQ(f.pop()->url, "d2");
    f.taskDone();
    EXPECT_FALSE(f.pop()); // empty and nobody active -> round over
}

TEST(DomainRateLimiter, SpacesRequestsToSameDomain) {
    DomainRateLimiter rl(std::chrono::milliseconds(20));
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 4; ++i) rl.acquire("a.com");
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    EXPECT_GE(ms, 55.0); // 3 gaps of 20 ms
    EXPECT_DOUBLE_EQ(rl.acquire("b.com"), 0.0); // a different domain is not delayed
}
