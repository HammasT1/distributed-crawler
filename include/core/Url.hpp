#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace dc {

/// An absolute, already-normalised http(s) URL split into components.
/// Instances are immutable value objects; create them via UrlNormalizer
/// (or Url::parse for already-normalised strings).
class Url {
public:
    Url() = default;
    Url(std::string scheme, std::string host, std::uint16_t port,
        std::string path, std::string query);

    /// Parse an absolute URL string *without* normalising it.
    /// Returns nullopt for anything that is not a syntactically valid http(s) URL.
    static std::optional<Url> parse(const std::string& text);

    const std::string& scheme() const noexcept { return scheme_; }
    const std::string& host()   const noexcept { return host_; }
    std::uint16_t      port()   const noexcept { return port_; }
    const std::string& path()   const noexcept { return path_; }
    const std::string& query()  const noexcept { return query_; }

    /// True if the port is the scheme's default (80 for http, 443 for https).
    bool hasDefaultPort() const noexcept;

    /// "Domain" used for ownership + politeness: host, plus ":port" when the
    /// port is non-default. Two fake sites on 127.0.0.1:8001 and :8002 are
    /// therefore two different domains, which is exactly what we want.
    std::string domain() const;

    /// scheme://host[:port]
    std::string origin() const;

    /// path[?query] - what robots.txt rules are matched against.
    std::string pathAndQuery() const;

    std::string toString() const;

    friend bool operator==(const Url& a, const Url& b) {
        return a.toString() == b.toString();
    }

private:
    std::string   scheme_;
    std::string   host_;
    std::uint16_t port_ = 0;
    std::string   path_  = "/";
    std::string   query_;
};

} // namespace dc
