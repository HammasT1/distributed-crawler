#pragma once
#include "parse/ILinkExtractor.hpp"

namespace dc {

/// Spec-compliant HTML5 parsing with Google's gumbo-parser. Robust against
/// malformed markup (unclosed tags, attributes without quotes, ...).
/// Skips links marked rel="nofollow" (politeness).
class GumboLinkExtractor final : public ILinkExtractor {
public:
    ExtractResult extract(const std::string& html) const override;
    std::string name() const override { return "gumbo"; }
};

} // namespace dc
