#include "parse/RegexLinkExtractor.hpp"

namespace dc {
namespace {
constexpr auto kFlags = std::regex::ECMAScript | std::regex::icase | std::regex::optimize;

std::string firstGroup(const std::smatch& m) {
    for (std::size_t g = 1; g < m.size(); ++g)
        if (m[g].matched) return m[g].str();
    return {};
}
} // namespace

RegexLinkExtractor::RegexLinkExtractor()
    : anchor_(R"re(<a\s[^>]*?href\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>"']+)))re", kFlags),
      title_(R"re(<title[^>]*>([^<]*)<)re", kFlags),
      base_(R"re(<base\s[^>]*?href\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>"']+)))re", kFlags) {}

ExtractResult RegexLinkExtractor::extract(const std::string& html) const {
    ExtractResult res;
    for (auto it = std::sregex_iterator(html.begin(), html.end(), anchor_);
         it != std::sregex_iterator(); ++it) {
        const std::string href = firstGroup(*it);
        if (!href.empty()) res.links.push_back(href);
    }
    std::smatch m;
    if (std::regex_search(html, m, title_)) res.title = collapseWhitespace(m[1].str());
    if (std::regex_search(html, m, base_)) res.baseHref = firstGroup(m);
    return res;
}

} // namespace dc
