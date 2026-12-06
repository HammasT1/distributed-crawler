#pragma once
#include <string>
#include <vector>

namespace dc {

struct ExtractResult {
    std::vector<std::string> links;   ///< raw href values (not yet resolved)
    std::string              title;
    std::string              baseHref; ///< value of <base href>, if present
};

/// Strategy interface for pulling links out of an HTML document.
/// Implementations are stateless (const extract) and therefore thread-safe.
class ILinkExtractor {
public:
    virtual ~ILinkExtractor() = default;
    virtual ExtractResult extract(const std::string& html) const = 0;
    virtual std::string name() const = 0;
};

/// Collapse runs of whitespace and trim - shared by both extractors for titles.
std::string collapseWhitespace(const std::string& s);

} // namespace dc
