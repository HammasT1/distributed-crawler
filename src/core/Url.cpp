#include "core/Url.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace dc {

Url::Url(std::string scheme, std::string host, std::uint16_t port,
         std::string path, std::string query)
    : scheme_(std::move(scheme)), host_(std::move(host)), port_(port),
      path_(std::move(path)), query_(std::move(query)) {
    if (path_.empty()) path_ = "/";
}

std::optional<Url> Url::parse(const std::string& text) {
    const auto schemeEnd = text.find("://");
    if (schemeEnd == std::string::npos || schemeEnd == 0) return std::nullopt;

    std::string scheme = text.substr(0, schemeEnd);
    std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (scheme != "http" && scheme != "https") return std::nullopt;

    const auto authStart = schemeEnd + 3;
    const auto authEnd   = text.find_first_of("/?#", authStart);
    std::string authority = text.substr(authStart, authEnd == std::string::npos
                                                       ? std::string::npos
                                                       : authEnd - authStart);
    // Strip userinfo (user:pass@) - never needed by a crawler.
    if (const auto at = authority.rfind('@'); at != std::string::npos)
        authority = authority.substr(at + 1);
    if (authority.empty()) return std::nullopt;

    std::string host = authority;
    std::uint16_t port = scheme == "https" ? 443 : 80;
    // IPv6 literals ([::1]:8080) are rare for crawling; we support them minimally.
    const auto closeBracket = authority.find(']');
    const auto colon = authority.rfind(':');
    if (colon != std::string::npos &&
        (closeBracket == std::string::npos || colon > closeBracket)) {
        host = authority.substr(0, colon);
        const std::string portStr = authority.substr(colon + 1);
        if (!portStr.empty()) {
            if (portStr.size() > 5 ||
                !std::all_of(portStr.begin(), portStr.end(),
                             [](unsigned char c) { return std::isdigit(c) != 0; }))
                return std::nullopt;
            const unsigned long p = std::stoul(portStr);
            if (p == 0 || p > 65535) return std::nullopt;
            port = static_cast<std::uint16_t>(p);
        }
    }
    if (host.empty()) return std::nullopt;
    for (const char ch : host) {
        const auto c = static_cast<unsigned char>(ch);
        if (!(std::isalnum(c) || c == '-' || c == '.' || c == '_' ||
              c == '[' || c == ']' || c == ':'))
            return std::nullopt;
    }

    std::string path = "/";
    std::string query;
    if (authEnd != std::string::npos) {
        std::string rest = text.substr(authEnd);
        if (const auto hash = rest.find('#'); hash != std::string::npos) rest.resize(hash);
        const auto q = rest.find('?');
        if (q != std::string::npos) {
            query = rest.substr(q + 1);
            rest.resize(q);
        }
        if (!rest.empty()) path = rest;
    }
    return Url(std::move(scheme), std::move(host), port, std::move(path), std::move(query));
}

bool Url::hasDefaultPort() const noexcept {
    return (scheme_ == "http" && port_ == 80) || (scheme_ == "https" && port_ == 443);
}

std::string Url::domain() const {
    return hasDefaultPort() ? host_ : host_ + ':' + std::to_string(port_);
}

std::string Url::origin() const { return scheme_ + "://" + domain(); }

std::string Url::pathAndQuery() const {
    return query_.empty() ? path_ : path_ + '?' + query_;
}

std::string Url::toString() const { return origin() + pathAndQuery(); }

} // namespace dc
