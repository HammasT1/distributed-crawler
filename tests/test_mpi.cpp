// Pure-logic tests of the distribution layer (no MPI runtime needed):
// batch serialisation and URL->rank partitioning. The real multi-rank runs are
// covered by scripts/e2e_test.sh (ctest -R e2e).
#include "core/Metrics.hpp"
#include "core/UrlNormalizer.hpp"
#include "mpi/MpiCommunicator.hpp"
#include "mpi/Partitioner.hpp"

#include <gtest/gtest.h>
#include <map>
#include <set>

using namespace dc;

TEST(MpiSerialization, RoundTrip) {
    std::vector<UrlItem> items = {
        {"http://a.com/", 0},
        {"http://b.com/x?y=1&z=%20", 7},
        {"", 3},                                  // empty string survives
        {std::string("http://c.com/\0null", 18), 2}, // embedded NUL byte survives
        {std::string(5000, 'x'), 42},             // long URL
    };
    const auto buf = MpiCommunicator::serialize(items);
    const auto back = MpiCommunicator::deserialize(buf.data(), buf.size());
    ASSERT_EQ(back.size(), items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        EXPECT_EQ(back[i].url, items[i].url);
        EXPECT_EQ(back[i].depth, items[i].depth);
    }
}

TEST(MpiSerialization, EmptyBatchIsZeroBytes) {
    EXPECT_TRUE(MpiCommunicator::serialize({}).empty());
    EXPECT_TRUE(MpiCommunicator::deserialize(nullptr, 0).empty());
}

TEST(MpiSerialization, ExactWireSize) {
    // 4 (count) + per item: 4 (len) + url bytes + 4 (depth)
    const auto buf = MpiCommunicator::serialize({{"abc", 1}, {"de", 2}});
    EXPECT_EQ(buf.size(), 4u + (4 + 3 + 4) + (4 + 2 + 4));
}

TEST(MpiSerialization, RejectsCorruptInput) {
    auto buf = MpiCommunicator::serialize({{"http://a.com/", 1}, {"http://b.com/", 2}});
    // every possible truncation must be detected, never read out of bounds
    for (std::size_t cut = 1; cut < buf.size(); ++cut)
        EXPECT_THROW(MpiCommunicator::deserialize(buf.data(), cut), std::runtime_error) << cut;
    auto extra = buf;
    extra.push_back('!');
    EXPECT_THROW(MpiCommunicator::deserialize(extra.data(), extra.size()), std::runtime_error);
    std::vector<char> bogus = {'\xff', '\xff', '\xff', '\x7f', 0, 0, 0, 0};
    EXPECT_THROW(MpiCommunicator::deserialize(bogus.data(), bogus.size()), std::runtime_error);
}

TEST(Partitioner, DomainPartitioningKeepsDomainTogether) {
    const Partitioner p(4, PartitionKind::Domain);
    const UrlNormalizer n;
    const int owner = p.owner(*n.normalize("http://site.com/a"));
    for (const char* u : {"http://site.com/b", "http://site.com/x/y/z?q=1", "http://SITE.com:80/"})
        EXPECT_EQ(p.owner(*n.normalize(u)), owner) << u;
    // a different port is a different domain (our localhost test sites rely on this)
    EXPECT_EQ(n.normalize("http://127.0.0.1:8001/")->domain(), "127.0.0.1:8001");
}

TEST(Partitioner, DeterministicAndInRange) {
    const Partitioner a(7, PartitionKind::Url), b(7, PartitionKind::Url);
    for (int i = 0; i < 1000; ++i) {
        const std::string key = "http://d" + std::to_string(i % 13) + ".com/p" + std::to_string(i);
        const int r = a.ownerOfKey(key);
        EXPECT_GE(r, 0);
        EXPECT_LT(r, 7);
        EXPECT_EQ(r, b.ownerOfKey(key)); // every rank computes the same owner
    }
}

TEST(Partitioner, ReasonablyBalanced) {
    const Partitioner p(4, PartitionKind::Url);
    std::map<int, int> counts;
    constexpr int n = 40000;
    for (int i = 0; i < n; ++i) ++counts[p.ownerOfKey("http://x.com/page" + std::to_string(i))];
    for (const auto& [rank, c] : counts) {
        EXPECT_GT(c, n / 4 * 0.95) << rank;
        EXPECT_LT(c, n / 4 * 1.05) << rank;
    }
}

TEST(Partitioner, SingleRankOwnsEverything) {
    const Partitioner p(1, PartitionKind::Domain);
    EXPECT_EQ(p.ownerOfKey("anything"), 0);
    EXPECT_THROW(Partitioner(0, PartitionKind::Domain), std::invalid_argument);
}

TEST(RankMetrics, PackUnpackRoundTrip) {
    RankMetrics m;
    m.rank = 3;
    m.pages = 123;
    m.syncWaitMs = 4.5;
    m.frontierLeft = 9;
    const auto v = m.pack();
    ASSERT_EQ(v.size(), RankMetrics::kFieldCount);
    const RankMetrics back = RankMetrics::unpack(v.data());
    EXPECT_EQ(back.rank, 3);
    EXPECT_EQ(back.pages, 123);
    EXPECT_EQ(back.syncWaitMs, 4.5);
    EXPECT_EQ(back.frontierLeft, 9);
}
