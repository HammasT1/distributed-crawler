#pragma once
#include "net/IFetcher.hpp"

#include <cstddef>
#include <optional>

namespace dc {

/// Deterministic in-process "web" used for unit tests and network-free runs.
///
/// Page i (0 <= i < pages) lives on domain "mock<i % domains>.test" at
/// /p<i>.html. It links to its binary-tree children 2i+1 and 2i+2 (so every
/// page is reachable from p0) plus (links-2) pseudo-random pages chosen by a
/// hash, so cross-domain links are common. Some pages also link to:
///   /private/...  (disallowed by robots.txt),  /file<i>.pdf (non-HTML),
///   /missing<i>.html (404).
/// Latency is a deterministic function of the URL in [minMs, maxMs] and is
/// simulated with sleep_for, so threads overlap just like real network waits.
/// Stateless => trivially thread-safe.
class MockFetcher final : public IFetcher {
public:
    MockFetcher(std::size_t pages, std::size_t domains, std::size_t links,
                int latencyMinMs = 0, int latencyMaxMs = 0);

    FetchResult fetch(const std::string& url, Resource kind) override;
    std::string name() const override { return "mock"; }

    /// URL of page i - handy for seeds and tests.
    std::string pageUrl(std::size_t i) const;
    static std::string domainName(std::size_t d);

private:
    std::optional<std::size_t> pageIndex(const std::string& host, const std::string& path) const;
    std::string renderPage(std::size_t i) const;

    std::size_t pages_, domains_, links_;
    int latMin_, latMax_;
};

} // namespace dc
