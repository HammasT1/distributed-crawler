#include "parse/GumboLinkExtractor.hpp"

#include <cctype>
#include <memory>
#include <vector>
#include <gumbo.h>

namespace dc {

namespace {

/// RAII owner for the gumbo parse tree (gumbo is a C library).
struct GumboDeleter {
    void operator()(GumboOutput* o) const noexcept { gumbo_destroy_output(&kGumboDefaultOptions, o); }
};
using GumboPtr = std::unique_ptr<GumboOutput, GumboDeleter>;

std::string textOf(const GumboNode* node) {
    std::string out;
    if (node->type != GUMBO_NODE_ELEMENT) return out;
    const GumboVector& ch = node->v.element.children;
    for (unsigned i = 0; i < ch.length; ++i) {
        const auto* c = static_cast<const GumboNode*>(ch.data[i]);
        if (c->type == GUMBO_NODE_TEXT || c->type == GUMBO_NODE_WHITESPACE) out += c->v.text.text;
    }
    return out;
}

bool hasNofollow(const GumboElement& el) {
    const GumboAttribute* rel = gumbo_get_attribute(&el.attributes, "rel");
    if (!rel) return false;
    std::string v = rel->value;
    for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v.find("nofollow") != std::string::npos;
}

} // namespace

ExtractResult GumboLinkExtractor::extract(const std::string& html) const {
    ExtractResult res;
    GumboPtr out(gumbo_parse_with_options(&kGumboDefaultOptions, html.data(), html.size()));
    if (!out) return res;

    // Iterative DFS with an explicit stack: deeply nested (or adversarial)
    // HTML cannot overflow the thread's stack, which is small for OpenMP workers.
    std::vector<const GumboNode*> stack{out->root};
    while (!stack.empty()) {
        const GumboNode* node = stack.back();
        stack.pop_back();
        if (node->type != GUMBO_NODE_ELEMENT) continue;
        const GumboElement& el = node->v.element;

        if (el.tag == GUMBO_TAG_A || el.tag == GUMBO_TAG_AREA) {
            if (const GumboAttribute* href = gumbo_get_attribute(&el.attributes, "href"))
                if (!hasNofollow(el)) res.links.emplace_back(href->value);
        } else if (el.tag == GUMBO_TAG_TITLE && res.title.empty()) {
            res.title = collapseWhitespace(textOf(node));
        } else if (el.tag == GUMBO_TAG_BASE && res.baseHref.empty()) {
            if (const GumboAttribute* href = gumbo_get_attribute(&el.attributes, "href"))
                res.baseHref = href->value;
        }
        // Push children in reverse so links come out in document order.
        for (unsigned i = el.children.length; i-- > 0;)
            stack.push_back(static_cast<const GumboNode*>(el.children.data[i]));
    }
    return res;
}

} // namespace dc
