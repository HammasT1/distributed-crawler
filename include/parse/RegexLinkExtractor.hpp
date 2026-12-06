#pragma once
#include "parse/ILinkExtractor.hpp"

#include <regex>

namespace dc {

/// Lightweight fallback extractor based on std::regex. Faster to set up and
/// has no dependencies, but is not a real HTML parser: it can be fooled by
/// links inside comments or scripts. Used to compare against Gumbo.
///
/// The std::regex objects are compiled once in the constructor and only read
/// afterwards; std::regex_search on a const regex is safe from many threads.
class RegexLinkExtractor final : public ILinkExtractor {
public:
    RegexLinkExtractor();
    ExtractResult extract(const std::string& html) const override;
    std::string name() const override { return "regex"; }

private:
    std::regex anchor_;
    std::regex title_;
    std::regex base_;
};

} // namespace dc
