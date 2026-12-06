#include "parse/RobotsRules.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace dc {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r") - b + 1);
}

/// "PDC-DistributedCrawler/1.0 (+info)" -> "pdc-distributedcrawler"
std::string productToken(const std::string& ua) {
    std::string tok;
    for (const char c : ua) {
        if (c == '/' || c == ' ' || c == '(') break;
        tok += c;
    }
    return lower(tok);
}

struct Group {
    std::vector<std::string> agents;
    std::vector<std::pair<std::string, bool>> rules;
    std::optional<double> delay;
};

} // namespace

RobotsRules RobotsRules::disallowAll() {
    RobotsRules r;
    r.rules_.push_back({"/", false});
    return r;
}

bool RobotsRules::patternMatches(const std::string& pattern, const std::string& path) {
    // Iterative wildcard matcher with backtracking to the last '*'.
    // Patterns are prefix matches unless they end with '$'.
    std::string pat = pattern;
    bool anchored = false;
    if (!pat.empty() && pat.back() == '$') {
        anchored = true;
        pat.pop_back();
    }
    std::size_t p = 0, s = 0, starP = std::string::npos, starS = 0;
    while (s < path.size()) {
        if (p < pat.size() && pat[p] == '*') {
            starP = p++;
            starS = s;
        } else if (p < pat.size() && pat[p] == path[s]) {
            ++p;
            ++s;
        } else if (p == pat.size() && !anchored) {
            return true; // pattern consumed: prefix match
        } else if (starP != std::string::npos) {
            p = starP + 1;
            s = ++starS;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') ++p;
    return p == pat.size();
}

RobotsRules RobotsRules::parse(const std::string& robotsTxt, const std::string& userAgent) {
    const std::string token = productToken(userAgent);
    std::vector<Group> groups;
    bool lastWasAgent = false;

    std::istringstream in(robotsTxt);
    std::string line;
    while (std::getline(in, line)) {
        if (const auto hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));

        if (key == "user-agent") {
            // Consecutive User-agent lines share one group.
            if (!lastWasAgent || groups.empty()) groups.emplace_back();
            groups.back().agents.push_back(lower(value));
            lastWasAgent = true;
            continue;
        }
        lastWasAgent = false;
        if (groups.empty()) continue; // rules before any User-agent are ignored
        if (key == "disallow") {
            if (!value.empty()) groups.back().rules.emplace_back(value, false);
        } else if (key == "allow") {
            if (!value.empty()) groups.back().rules.emplace_back(value, true);
        } else if (key == "crawl-delay") {
            try {
                groups.back().delay = std::stod(value);
            } catch (const std::exception&) { /* ignore malformed value */ }
        }
    }

    // Pick the most specific group: exact product-token match beats "*".
    const Group* chosen = nullptr;
    for (const auto& g : groups)
        for (const auto& a : g.agents)
            if (!token.empty() && a != "*" && token.find(a) != std::string::npos) chosen = &g;
    if (!chosen)
        for (const auto& g : groups)
            if (std::find(g.agents.begin(), g.agents.end(), "*") != g.agents.end()) {
                chosen = &g;
                break;
            }

    RobotsRules r;
    if (chosen) {
        for (const auto& [pat, allow] : chosen->rules) r.rules_.push_back({pat, allow});
        r.crawlDelay_ = chosen->delay;
    }
    return r;
}

bool RobotsRules::isAllowed(const std::string& pathAndQuery) const {
    const Rule* best = nullptr;
    for (const auto& rule : rules_) {
        if (!patternMatches(rule.pattern, pathAndQuery)) continue;
        if (!best || rule.pattern.size() > best->pattern.size() ||
            (rule.pattern.size() == best->pattern.size() && rule.allow))
            best = &rule;
    }
    return best == nullptr || best->allow;
}

} // namespace dc
