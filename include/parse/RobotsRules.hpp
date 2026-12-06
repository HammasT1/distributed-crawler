#pragma once
#include <optional>
#include <string>
#include <vector>

namespace dc {

/// Parsed robots.txt rules that apply to *our* user agent.
///
/// Semantics (RFC 9309):
///  * the group whose User-agent token matches our product token wins,
///    otherwise the "*" group, otherwise everything is allowed;
///  * among matching Allow/Disallow rules the longest pattern wins and Allow
///    wins ties; '*' is a wildcard and a trailing '$' anchors the end;
///  * "Disallow:" with an empty value allows everything.
class RobotsRules {
public:
    /// `userAgent` may be a full UA string ("MyBot/1.0 (+url)"); the product
    /// token ("mybot") is extracted and matched case-insensitively.
    static RobotsRules parse(const std::string& robotsTxt, const std::string& userAgent);
    static RobotsRules allowAll() { return {}; }
    static RobotsRules disallowAll();

    bool isAllowed(const std::string& pathAndQuery) const;
    std::optional<double> crawlDelaySeconds() const { return crawlDelay_; }
    std::size_t ruleCount() const { return rules_.size(); }

    static bool patternMatches(const std::string& pattern, const std::string& path);

private:
    struct Rule {
        std::string pattern;
        bool allow;
    };
    std::vector<Rule>     rules_;
    std::optional<double> crawlDelay_;
};

} // namespace dc
