#pragma once
#include "core/Url.hpp"
#include "net/IFetcher.hpp"
#include "parse/RobotsRules.hpp"

#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace dc {

/// Per-domain cache of robots.txt rules, shared by all threads of a rank.
///
/// Concurrency design ("single-flight"): when two threads ask for the same
/// unknown domain simultaneously we want exactly ONE robots.txt download.
/// The first thread inserts a std::shared_future into the map while holding
/// the mutex, releases the mutex, downloads, then fulfils the promise. Other
/// threads find the future and block on .get() until it is ready. The mutex
/// is never held during network I/O, so lookups for other domains proceed.
///
/// Because of domain-based partitioning, each domain is crawled by exactly
/// one rank, so robots.txt is also fetched once per crawl globally.
class RobotsCache {
public:
    using RulesPtr = std::shared_ptr<const RobotsRules>;

    RobotsCache(IFetcher& fetcher, std::string userAgent, bool enabled);

    bool isAllowed(const Url& url);
    /// Rules for the URL's origin (fetching robots.txt on first use).
    RulesPtr rulesFor(const Url& url);

    std::size_t fetchCount() const noexcept { return fetches_.load(); }

private:
    RulesPtr download(const Url& url);

    IFetcher&   fetcher_;
    std::string userAgent_;
    bool        enabled_;
    std::mutex  mutex_;
    std::unordered_map<std::string, std::shared_future<RulesPtr>> cache_;
    std::atomic<std::size_t> fetches_{0};
};

} // namespace dc
