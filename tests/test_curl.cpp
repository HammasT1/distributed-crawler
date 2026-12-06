// Integration tests for CurlFetcher against tools/serve.py.
// They are SKIPPED unless a test server is reachable at $DC_TEST_SERVER
// (default http://127.0.0.1:8001). scripts/e2e_test.sh starts one.
#include "net/CurlFetcher.hpp"

#include <cstdlib>
#include <gtest/gtest.h>

using namespace dc;

class CurlFetcherTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { global_ = std::make_unique<CurlGlobal>(); }
    static void TearDownTestSuite() { global_.reset(); }

    void SetUp() override {
        const char* env = std::getenv("DC_TEST_SERVER");
        base_ = env ? env : "http://127.0.0.1:8001";
        CurlFetcher::Options o;
        o.userAgent = "PDC-DistributedCrawler/test";
        o.timeoutMs = 1500;
        o.maxRedirects = 3;
        fetcher_ = std::make_unique<CurlFetcher>(o);
        if (!fetcher_->fetch(base_ + "/robots.txt", Resource::Robots).ok())
            GTEST_SKIP() << "no test server at " << base_ << " (run tools/serve.py)";
    }

    static std::unique_ptr<CurlGlobal> global_;
    std::string base_;
    std::unique_ptr<CurlFetcher> fetcher_;
};
std::unique_ptr<CurlGlobal> CurlFetcherTest::global_;

TEST_F(CurlFetcherTest, FetchesHtml) {
    const auto r = fetcher_->fetch(base_ + "/page0.html", Resource::Page);
    EXPECT_TRUE(r.ok()) << r.error;
    EXPECT_TRUE(r.isHtml());
    EXPECT_NE(r.body.find("<title>"), std::string::npos);
}

TEST_F(CurlFetcherTest, Http404) {
    const auto r = fetcher_->fetch(base_ + "/definitely-missing.html", Resource::Page);
    EXPECT_EQ(r.status, 404);
    EXPECT_FALSE(r.ok());
    EXPECT_EQ(r.error, "http-404");
}

TEST_F(CurlFetcherTest, FollowsRedirect) {
    const auto r = fetcher_->fetch(base_ + "/old0.html", Resource::Page);
    EXPECT_TRUE(r.ok()) << r.error;
    EXPECT_EQ(r.redirects, 1);
    EXPECT_EQ(r.effectiveUrl, base_ + "/page0.html");
}

TEST_F(CurlFetcherTest, RedirectLoopIsBounded) {
    const auto r = fetcher_->fetch(base_ + "/redirect-loop.html", Resource::Page);
    EXPECT_FALSE(r.ok());
    EXPECT_FALSE(r.error.empty());
}

TEST_F(CurlFetcherTest, AbortsNonHtml) {
    const auto r = fetcher_->fetch(base_ + "/report.pdf", Resource::Page);
    EXPECT_EQ(r.error, "non-html");
    EXPECT_TRUE(r.body.empty());
}

TEST_F(CurlFetcherTest, Timeout) {
    const auto r = fetcher_->fetch(base_ + "/slow.html", Resource::Page);
    EXPECT_FALSE(r.ok());
    EXPECT_LT(r.elapsedMs, 3000.0);
}

TEST_F(CurlFetcherTest, ConnectionRefused) {
    const auto r = fetcher_->fetch("http://127.0.0.1:1/", Resource::Page);
    EXPECT_EQ(r.status, 0);
    EXPECT_FALSE(r.error.empty());
}
