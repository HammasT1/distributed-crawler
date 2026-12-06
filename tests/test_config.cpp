#include "core/Config.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using dc::Config;

TEST(Config, JsonRoundTrip) {
    Config c;
    c.mode = dc::Mode::Hybrid;
    c.threads = 4;
    c.seeds = {"http://a.com/"};
    c.visited = dc::VisitedKind::Bloom;
    c.mockLatencyMaxMs = 7;
    const Config d = Config::fromJson(c.toJson());
    EXPECT_EQ(d.toJson(), c.toJson());
}

TEST(Config, CliOverridesFile) {
    const char* argv[] = {"crawler", "--mode", "openmp", "--threads", "8",
                          "--seed", "http://x.com/", "--max-pages", "50",
                          "--mock-latency", "5,10", "--fetcher", "mock"};
    bool help = false;
    const Config c = Config::fromArgs(13, argv, help);
    EXPECT_FALSE(help);
    EXPECT_EQ(c.mode, dc::Mode::OpenMP);
    EXPECT_EQ(c.threads, 8);
    ASSERT_EQ(c.seeds.size(), 1u);
    EXPECT_EQ(c.maxPages, 50u);
    EXPECT_EQ(c.mockLatencyMinMs, 5);
    EXPECT_EQ(c.mockLatencyMaxMs, 10);
    EXPECT_EQ(c.fetcher, dc::FetcherKind::Mock);
    EXPECT_NO_THROW(c.validate());
}

TEST(Config, RejectsBadInput) {
    bool help = false;
    const char* bad1[] = {"crawler", "--mode", "turbo"};
    EXPECT_THROW(Config::fromArgs(3, bad1, help), std::invalid_argument);
    const char* bad2[] = {"crawler", "--threads", "-3"};
    EXPECT_THROW(Config::fromArgs(3, bad2, help), std::invalid_argument);
    const char* bad3[] = {"crawler", "--bogus"};
    EXPECT_THROW(Config::fromArgs(2, bad3, help), std::invalid_argument);

    Config c;
    c.seeds = {"http://a.com/"};
    c.mode = dc::Mode::Sequential;
    c.threads = 4;
    EXPECT_THROW(c.validate(), std::invalid_argument);
}
