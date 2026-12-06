#include "parse/ILinkExtractor.hpp"

#include <cctype>

namespace dc {

std::string collapseWhitespace(const std::string& s) {
    std::string out;
    bool space = false;
    for (const char ch : s) {
        if (std::isspace(static_cast<unsigned char>(ch))) {
            space = !out.empty();
        } else {
            if (space) out += ' ';
            out += ch;
            space = false;
        }
    }
    return out;
}

} // namespace dc
