#include "net/DomainRateLimiter.hpp"

#include <algorithm>
#include <thread>

namespace dc {

DomainRateLimiter::DomainRateLimiter(std::chrono::milliseconds defaultDelay)
    : defaultDelay_(defaultDelay) {}

void DomainRateLimiter::setDomainDelay(const std::string& domain, std::chrono::milliseconds delay) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto& e = domains_[domain];
    e.delay = std::max(delay, defaultDelay_);
}

double DomainRateLimiter::acquire(const std::string& domain) {
    const auto now = Clock::now();
    Clock::time_point slot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto [it, inserted] = domains_.try_emplace(domain);
        Entry& e = it->second;
        if (inserted) e.delay = defaultDelay_;
        if (e.delay.count() == 0) return 0.0; // fast path: no politeness delay
        slot = std::max(now, e.next);
        e.next = slot + e.delay; // reserve: the next caller gets a later slot
    }
    if (slot > now) std::this_thread::sleep_until(slot); // sleep without holding the lock
    return std::chrono::duration<double, std::milli>(slot - now).count();
}

} // namespace dc
