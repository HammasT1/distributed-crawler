#include "net/MockFetcher.hpp"
#include "net/RobotsCache.hpp"
#include "parse/RobotsRules.hpp"

#include <atomic>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

using namespace dc;

const char* kUa = "PDC-DistributedCrawler/1.0 (+student project)";

TEST(RobotsRules, WildcardGroup) {
    const auto r = RobotsRules::parse("User-agent: *\nDisallow: /private/\nDisallow: /tmp\n", kUa);
    EXPECT_TRUE(r.isAllowed("/"));
    EXPECT_TRUE(r.isAllowed("/public/x.html"));
    EXPECT_FALSE(r.isAllowed("/private/x.html"));
    EXPECT_FALSE(r.isAllowed("/tmp"));
    EXPECT_FALSE(r.isAllowed("/tmpfile")); // prefix match
}

TEST(RobotsRules, SpecificAgentBeatsWildcard) {
    const std::string txt =
        "User-agent: *\nDisallow: /\n\n"
        "User-agent: pdc-distributedcrawler\nDisallow: /secret\n";
    const auto r = RobotsRules::parse(txt, kUa);
    EXPECT_TRUE(r.isAllowed("/index.html"));
    EXPECT_FALSE(r.isAllowed("/secret/a"));
    // Another bot falls back to "*"
    const auto other = RobotsRules::parse(txt, "OtherBot/2.0");
    EXPECT_FALSE(other.isAllowed("/index.html"));
}

TEST(RobotsRules, LongestMatchAndAllowWinsTie) {
    const auto r = RobotsRules::parse(
        "User-agent: *\nDisallow: /docs/\nAllow: /docs/public/\nAllow: /x\nDisallow: /x\n", kUa);
    EXPECT_FALSE(r.isAllowed("/docs/internal"));
    EXPECT_TRUE(r.isAllowed("/docs/public/page"));
    EXPECT_TRUE(r.isAllowed("/x")); // equal length -> Allow wins
}

TEST(RobotsRules, WildcardsAndAnchors) {
    EXPECT_TRUE(RobotsRules::patternMatches("/*.pdf$", "/a/b/file.pdf"));
    EXPECT_FALSE(RobotsRules::patternMatches("/*.pdf$", "/a/file.pdf?x=1"));
    EXPECT_TRUE(RobotsRules::patternMatches("/*.pdf", "/a/file.pdf?x=1"));
    EXPECT_TRUE(RobotsRules::patternMatches("/a*c", "/abbbc/d"));
    EXPECT_FALSE(RobotsRules::patternMatches("/a*c$", "/abbbcd"));
}

TEST(RobotsRules, EmptyDisallowCommentsCrawlDelayAndJunk) {
    const auto r = RobotsRules::parse(
        "# comment\nUser-agent: * # trailing\nDisallow:\nCrawl-delay: 2.5\nthis is junk\n", kUa);
    EXPECT_TRUE(r.isAllowed("/anything"));
    ASSERT_TRUE(r.crawlDelaySeconds());
    EXPECT_DOUBLE_EQ(*r.crawlDelaySeconds(), 2.5);
    EXPECT_TRUE(RobotsRules::parse("", kUa).isAllowed("/x"));
}

TEST(RobotsRules, GroupedUserAgents) {
    const auto r = RobotsRules::parse(
        "User-agent: a\nUser-agent: pdc-distributedcrawler\nDisallow: /g\n", kUa);
    EXPECT_FALSE(r.isAllowed("/g"));
}

namespace {
/// Counts robots.txt requests so we can verify single-flight behaviour.
class CountingFetcher : public IFetcher {
public:
    std::atomic<int> robotsRequests{0};
    FetchResult fetch(const std::string& url, Resource) override {
        FetchResult r;
        r.effectiveUrl = url;
        if (url.find("/robots.txt") != std::string::npos) {
            ++robotsRequests;
            std::this_thread::sleep_for(std::chrono::milliseconds(30)); // make the race window wide
            r.status = 200;
            r.body = "User-agent: *\nDisallow: /no\n";
        } else {
            r.status = 404;
            r.error = "http-404";
        }
        return r;
    }
    std::string name() const override { return "counting"; }
};
} // namespace

TEST(RobotsCache, FetchesOncePerDomainUnderConcurrency) {
    CountingFetcher f;
    RobotsCache cache(f, kUa, true);
    const auto url = *Url::parse("http://a.com/no/x");
    std::vector<std::thread> ts;
    std::atomic<int> denied{0};
    for (int i = 0; i < 16; ++i)
        ts.emplace_back([&] { if (!cache.isAllowed(url)) ++denied; });
    for (auto& t : ts) t.join();
    EXPECT_EQ(f.robotsRequests.load(), 1);
    EXPECT_EQ(denied.load(), 16);
}

TEST(RobotsCache, MissingRobotsMeansAllowAll) {
    struct NotFound : IFetcher {
        FetchResult fetch(const std::string& url, Resource) override {
            FetchResult r;
            r.effectiveUrl = url;
            r.status = 404;
            r.error = "http-404";
            return r;
        }
        std::string name() const override { return "404"; }
    } nf;
    RobotsCache cache(nf, kUa, true);
    EXPECT_TRUE(cache.isAllowed(*Url::parse("http://a.test/private/a")));
}

TEST(RobotsCache, UsesMockRobots) {
    MockFetcher mock(10, 1, 2);
    RobotsCache cache(mock, kUa, true);
    EXPECT_FALSE(cache.isAllowed(*Url::parse("http://mock0.test/private/a")));
    EXPECT_TRUE(cache.isAllowed(*Url::parse("http://mock0.test/p0.html")));
    RobotsCache off(mock, kUa, false);
    EXPECT_TRUE(off.isAllowed(*Url::parse("http://mock0.test/private/a")));
}
