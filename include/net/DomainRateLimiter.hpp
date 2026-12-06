#pragma once
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>

namespace dc {

/// Enforces a minimum delay between consecutive requests to the same domain.
///
/// Concurrency design ("reservation"): acquire() takes the mutex only long
/// enough to compute and *reserve* the next free slot for the domain
/// (next = max(now, next) + delay), then sleeps WITHOUT the lock. So threads
/// fetching different domains never wait for each other, and threads hitting
/// the same domain are spaced exactly `delay` apart without busy-waiting.
class DomainRateLimiter {
public:
    using Clock = std::chrono::steady_clock;

    explicit DomainRateLimiter(std::chrono::milliseconds defaultDelay);

    /// Override the delay for one domain (e.g. from robots.txt Crawl-delay).
    /// The effective delay is max(default, override).
    void setDomainDelay(const std::string& domain, std::chrono::milliseconds delay);

    /// Block until this thread may contact `domain`. Returns time waited (ms).
    double acquire(const std::string& domain);

private:
    struct Entry {
        Clock::time_point next{};
        std::chrono::milliseconds delay{0};
    };
    std::chrono::milliseconds defaultDelay_;
    std::mutex mutex_;
    std::unordered_map<std::string, Entry> domains_;
};

} // namespace dc
