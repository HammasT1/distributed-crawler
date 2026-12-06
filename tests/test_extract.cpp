#include "parse/GumboLinkExtractor.hpp"
#include "parse/RegexLinkExtractor.hpp"

#include <gtest/gtest.h>
#include <memory>

using namespace dc;

class LinkExtractorTest : public ::testing::TestWithParam<std::string> {
protected:
    std::unique_ptr<ILinkExtractor> make() const {
        if (GetParam() == "gumbo") return std::make_unique<GumboLinkExtractor>();
        return std::make_unique<RegexLinkExtractor>();
    }
};

TEST_P(LinkExtractorTest, ExtractsLinksAndTitle) {
    const std::string html = R"(<!DOCTYPE html><html><head>
        <title>  Hello
           World </title></head><body>
        <a href="/a">A</a> <A HREF='b.html'>B</A>
        <a class="x" href=c.html>C</a>
        <a name="anchor-without-href">no</a>
        </body></html>)";
    const auto r = make()->extract(html);
    EXPECT_EQ(r.title, "Hello World");
    ASSERT_EQ(r.links.size(), 3u);
    EXPECT_EQ(r.links[0], "/a");
    EXPECT_EQ(r.links[1], "b.html");
    EXPECT_EQ(r.links[2], "c.html");
}

TEST_P(LinkExtractorTest, BaseHref) {
    const auto r = make()->extract(R"(<html><head><base href="http://x.com/dir/"></head>
                                      <body><a href="p">p</a></body></html>)");
    EXPECT_EQ(r.baseHref, "http://x.com/dir/");
}

TEST_P(LinkExtractorTest, EmptyAndGarbageInput) {
    EXPECT_TRUE(make()->extract("").links.empty());
    EXPECT_NO_THROW(make()->extract("<<<a href=<<>>><div><<"));
    EXPECT_NO_THROW(make()->extract(std::string(100000, '<')));
}

INSTANTIATE_TEST_SUITE_P(Both, LinkExtractorTest, ::testing::Values("gumbo", "regex"));

TEST(GumboLinkExtractor, HandlesMalformedHtmlAndNofollow) {
    GumboLinkExtractor g;
    // Unclosed tags, unquoted attributes, nofollow - a real parser copes.
    const auto r = g.extract("<html><body><div><p><a href=/one>1<a href='/two' rel=\"NoFollow\">2"
                             "<a href=\"/three\">3</body>");
    ASSERT_EQ(r.links.size(), 2u);
    EXPECT_EQ(r.links[0], "/one");
    EXPECT_EQ(r.links[1], "/three");
}

TEST(GumboLinkExtractor, IgnoresLinksInComments) {
    GumboLinkExtractor g;
    RegexLinkExtractor re;
    const std::string html = "<body><!-- <a href=\"/hidden\">x</a> --><a href=\"/real\">r</a></body>";
    EXPECT_EQ(g.extract(html).links.size(), 1u);  // parser knows it's a comment
    EXPECT_EQ(re.extract(html).links.size(), 2u); // regex fallback does not (documented limitation)
}

TEST(GumboLinkExtractor, DeepNestingDoesNotOverflowStack) {
    std::string html;
    for (int i = 0; i < 20000; ++i) html += "<div>";
    html += "<a href=\"/deep\">d</a>";
    GumboLinkExtractor g;
    const auto r = g.extract(html);
    ASSERT_EQ(r.links.size(), 1u);
}
