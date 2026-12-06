#pragma once
#include <cstddef>
#include <string>

namespace dc {

/// Outcome of one HTTP GET.
struct FetchResult {
    long        status = 0;        ///< HTTP status; 0 when the transport failed
    std::string effectiveUrl;      ///< final URL after redirects
    std::string contentType;
    std::string body;
    std::size_t bytes = 0;         ///< bytes received (body may be truncated/empty)
    double      elapsedMs = 0.0;
    long        redirects = 0;
    std::string error;             ///< empty on success; else a short reason

    bool ok() const noexcept { return error.empty() && status >= 200 && status < 300; }
    bool isHtml() const noexcept {
        return contentType.find("text/html") != std::string::npos ||
               contentType.find("application/xhtml") != std::string::npos;
    }
};

/// What is being fetched: a crawlable page (HTML only; other content types
/// are aborted early) or a robots.txt file (plain text accepted).
enum class Resource { Page, Robots };

/// Strategy interface for fetching a URL.
///
/// CONTRACT: implementations must be safe to call concurrently from many
/// threads on the same instance - CrawlerNode shares one fetcher between all
/// threads of its OpenMP team.
class IFetcher {
public:
    virtual ~IFetcher() = default;
    virtual FetchResult fetch(const std::string& url, Resource kind) = 0;
    virtual std::string name() const = 0;
};

} // namespace dc
