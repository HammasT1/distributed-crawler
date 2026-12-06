#include "core/UrlNormalizer.hpp"

#include <gtest/gtest.h>

using dc::Url;
using dc::UrlNormalizer;

namespace {
std::string norm(const std::string& s, UrlNormalizer::Options o = {}) {
    const auto u = UrlNormalizer(o).normalize(s);
    return u ? u->toString() : "<invalid>";
}
std::string res(const std::string& base, const std::string& href) {
    UrlNormalizer n;
    const auto b = n.normalize(base);
    if (!b) return "<bad base>";
    const auto u = n.resolve(*b, href);
    return u ? u->toString() : "<invalid>";
}
} // namespace

TEST(Url, ParsesComponents) {
    const auto u = Url::parse("http://Example.com:8080/a/b?x=1#frag");
    ASSERT_TRUE(u);
    EXPECT_EQ(u->scheme(), "http");
    EXPECT_EQ(u->host(), "Example.com"); // parse() does not normalise
    EXPECT_EQ(u->port(), 8080);
    EXPECT_EQ(u->path(), "/a/b");
    EXPECT_EQ(u->query(), "x=1");
    EXPECT_EQ(u->domain(), "Example.com:8080");
}

TEST(Url, DomainOmitsDefaultPort) {
    EXPECT_EQ(Url::parse("https://a.org/")->domain(), "a.org");
    EXPECT_EQ(Url::parse("http://127.0.0.1:8001/")->domain(), "127.0.0.1:8001");
}

TEST(UrlNormalizer, LowercasesSchemeAndHost) {
    EXPECT_EQ(norm("HTTP://WWW.Example.COM/Path"), "http://www.example.com/Path");
}

TEST(UrlNormalizer, RemovesFragment) {
    EXPECT_EQ(norm("http://a.com/x#section"), "http://a.com/x");
}

TEST(UrlNormalizer, RemovesDefaultPorts) {
    EXPECT_EQ(norm("http://a.com:80/"), "http://a.com/");
    EXPECT_EQ(norm("https://a.com:443/x"), "https://a.com/x");
    EXPECT_EQ(norm("http://a.com:8080/"), "http://a.com:8080/");
}

TEST(UrlNormalizer, EmptyPathBecomesSlash) {
    EXPECT_EQ(norm("http://a.com"), "http://a.com/");
    EXPECT_EQ(norm("http://a.com?q=1"), "http://a.com/?q=1");
}

TEST(UrlNormalizer, DotSegmentsAndDoubleSlashes) {
    EXPECT_EQ(norm("http://a.com/a/./b/../c"), "http://a.com/a/c");
    EXPECT_EQ(norm("http://a.com//a///b"), "http://a.com/a/b");
    EXPECT_EQ(norm("http://a.com/../../x"), "http://a.com/x");
    EXPECT_EQ(UrlNormalizer::removeDotSegments("/a/b/.."), "/a/");
}

TEST(UrlNormalizer, TrailingSlashOption) {
    EXPECT_EQ(norm("http://a.com/docs/"), "http://a.com/docs/");
    UrlNormalizer::Options o;
    o.stripTrailingSlash = true;
    EXPECT_EQ(norm("http://a.com/docs/", o), "http://a.com/docs");
    EXPECT_EQ(norm("http://a.com/", o), "http://a.com/");
}

TEST(UrlNormalizer, PercentEncodingCanonical) {
    EXPECT_EQ(norm("http://a.com/a%2fb"), "http://a.com/a%2Fb");
    EXPECT_EQ(norm("http://a.com/a b"), "http://a.com/a%20b");
}

TEST(UrlNormalizer, SortQueryOption) {
    UrlNormalizer::Options o;
    o.sortQuery = true;
    EXPECT_EQ(norm("http://a.com/?b=2&a=1", o), "http://a.com/?a=1&b=2");
}

TEST(UrlNormalizer, RejectsMalformed) {
    EXPECT_EQ(norm(""), "<invalid>");
    EXPECT_EQ(norm("not a url"), "<invalid>");
    EXPECT_EQ(norm("ftp://a.com/"), "<invalid>");
    EXPECT_EQ(norm("http://"), "<invalid>");
    EXPECT_EQ(norm("http://a.com:99999/"), "<invalid>");
    EXPECT_EQ(norm("http://a.com:abc/"), "<invalid>");
    EXPECT_EQ(norm("http://a b.com/"), "<invalid>");
}

TEST(UrlNormalizer, ResolvesRelative) {
    const std::string base = "http://a.com/dir/page.html?x=1";
    EXPECT_EQ(res(base, "other.html"), "http://a.com/dir/other.html");
    EXPECT_EQ(res(base, "../up.html"), "http://a.com/up.html");
    EXPECT_EQ(res(base, "/abs"), "http://a.com/abs");
    EXPECT_EQ(res(base, "?y=2"), "http://a.com/dir/page.html?y=2");
    EXPECT_EQ(res(base, "//b.com/z"), "http://b.com/z");
    EXPECT_EQ(res(base, "https://c.com/"), "https://c.com/");
    EXPECT_EQ(res(base, "#top"), "http://a.com/dir/page.html?x=1");
    EXPECT_EQ(res(base, "  sub/  "), "http://a.com/dir/sub/");
}

TEST(UrlNormalizer, RejectsNonHttpLinks) {
    const std::string base = "http://a.com/";
    EXPECT_EQ(res(base, "mailto:x@y.com"), "<invalid>");
    EXPECT_EQ(res(base, "javascript:void(0)"), "<invalid>");
    EXPECT_EQ(res(base, "data:text/html,hi"), "<invalid>");
}

TEST(UrlNormalizer, EquivalentFormsCollide) {
    // The whole point: these all name the same resource -> same visited-set key.
    EXPECT_EQ(norm("HTTP://A.com:80/x/../y#f"), norm("http://a.com/y"));
}
