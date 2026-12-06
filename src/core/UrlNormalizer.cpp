#include "core/UrlNormalizer.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace dc {
namespace {

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n\f\v");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n\f\v");
    return s.substr(b, e - b + 1);
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

/// Uppercase hex digits in %xx escapes and percent-encode spaces / control chars.
std::string canonicalPercent(const std::string& s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '%' && i + 2 < s.size() &&
            std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += '%';
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(s[i + 1])));
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(s[i + 2])));
            i += 2;
        } else if (c <= 0x20 || c >= 0x7F) {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0xF];
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

/// Scheme of an href, if it has one ("mailto:x" -> "mailto"). Empty otherwise.
std::string schemeOf(const std::string& href) {
    for (std::size_t i = 0; i < href.size(); ++i) {
        const auto c = static_cast<unsigned char>(href[i]);
        if (c == ':') return i == 0 ? std::string{} : toLower(href.substr(0, i));
        const bool ok = std::isalpha(c) || (i > 0 && (std::isdigit(c) || c == '+' || c == '-' || c == '.'));
        if (!ok) return {};
    }
    return {};
}

/// Merge a relative path with the base path (RFC 3986 5.2.3).
std::string mergePaths(const std::string& basePath, const std::string& rel) {
    const auto slash = basePath.rfind('/');
    if (slash == std::string::npos) return "/" + rel;
    return basePath.substr(0, slash + 1) + rel;
}

} // namespace

std::string UrlNormalizer::removeDotSegments(const std::string& path) {
    // Split on '/', drop "." and "", pop on "..". Keep a trailing slash if the
    // input had one (or ended in "." / ".." which denote a directory).
    std::vector<std::string> out;
    std::stringstream ss(path);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") {
            if (!out.empty()) out.pop_back();
            continue;
        }
        out.push_back(seg);
    }
    const bool trailing = !path.empty() &&
        (path.back() == '/' ||
         (path.size() >= 2 && path.compare(path.size() - 2, 2, "/.") == 0) ||
         (path.size() >= 3 && path.compare(path.size() - 3, 3, "/..") == 0));

    std::string result;
    for (const auto& s : out) result += '/' + s;
    if (result.empty()) return "/";
    if (trailing) result += '/';
    return result;
}

std::optional<Url> UrlNormalizer::finish(const Url& u) const {
    std::string path = removeDotSegments(canonicalPercent(u.path()));
    if (opts_.stripTrailingSlash && path.size() > 1 && path.back() == '/') path.pop_back();

    std::string query = canonicalPercent(u.query());
    if (opts_.sortQuery && !query.empty()) {
        std::vector<std::string> parts;
        std::stringstream ss(query);
        std::string p;
        while (std::getline(ss, p, '&'))
            if (!p.empty()) parts.push_back(p);
        std::sort(parts.begin(), parts.end());
        query.clear();
        for (std::size_t i = 0; i < parts.size(); ++i) query += (i ? "&" : "") + parts[i];
    }
    std::string host = toLower(u.host());
    while (!host.empty() && host.back() == '.') host.pop_back(); // "example.com." == "example.com"
    if (host.empty()) return std::nullopt;
    return Url(u.scheme(), host, u.port(), path, query);
}

std::optional<Url> UrlNormalizer::normalize(const std::string& absolute) const {
    const auto parsed = Url::parse(trim(absolute));
    if (!parsed) return std::nullopt;
    return finish(*parsed);
}

std::optional<Url> UrlNormalizer::resolve(const Url& base, const std::string& rawHref) const {
    std::string href = trim(rawHref);
    // Strip the fragment first: "#top" alone means "this page" -> nothing new to crawl,
    // but we still return the base so callers can decide; links to self are deduped anyway.
    if (const auto h = href.find('#'); h != std::string::npos) href.resize(h);
    if (href.empty()) return finish(base);

    const std::string scheme = schemeOf(href);
    if (!scheme.empty()) {
        if (scheme != "http" && scheme != "https") return std::nullopt; // mailto:, javascript:, ...
        return normalize(href);
    }
    if (href.rfind("//", 0) == 0) return normalize(base.scheme() + ":" + href); // protocol-relative

    std::string path = base.path();
    std::string query = base.query();
    if (href[0] == '?') {
        query = href.substr(1);
    } else {
        std::string relPath = href;
        query.clear();
        if (const auto q = relPath.find('?'); q != std::string::npos) {
            query = relPath.substr(q + 1);
            relPath.resize(q);
        }
        path = relPath[0] == '/' ? relPath : mergePaths(base.path(), relPath);
    }
    return finish(Url(base.scheme(), base.host(), base.port(), path, query));
}

} // namespace dc
