#pragma once
#include "core/Url.hpp"

#include <optional>
#include <string>

namespace dc {

/// Turns raw href values into canonical absolute URLs so that the visited set
/// recognises the same page written in different ways.
///
/// Rules applied:
///  * resolve relative references against the base URL (RFC 3986 sec. 5.2)
///  * lowercase scheme and host
///  * drop fragments (#...) - they never change the server response
///  * drop default ports (:80 for http, :443 for https)
///  * remove dot segments ("/a/./b/../c" -> "/a/c") and collapse "//"
///  * uppercase percent-encoding hex digits (%2f -> %2F)
///  * empty path -> "/"; optionally strip a trailing slash on non-root paths
///  * reject non-http(s) schemes (mailto:, javascript:, ftp:, data:) and malformed input
class UrlNormalizer {
public:
    struct Options {
        bool stripTrailingSlash = false; ///< "/docs/" -> "/docs"
        bool sortQuery          = false; ///< "b=2&a=1" -> "a=1&b=2"
    };

    UrlNormalizer() = default;
    explicit UrlNormalizer(Options opts) : opts_(opts) {}

    /// Normalise an absolute URL.
    std::optional<Url> normalize(const std::string& absolute) const;

    /// Resolve `href` (possibly relative) against `base`, then normalise.
    std::optional<Url> resolve(const Url& base, const std::string& href) const;

    /// Exposed for testing.
    static std::string removeDotSegments(const std::string& path);

private:
    std::optional<Url> finish(const Url& u) const;
    Options opts_{};
};

} // namespace dc
