#include "net/RobotsCache.hpp"

#include "io/Logger.hpp"

namespace dc {

RobotsCache::RobotsCache(IFetcher& fetcher, std::string userAgent, bool enabled)
    : fetcher_(fetcher), userAgent_(std::move(userAgent)), enabled_(enabled) {}

RobotsCache::RulesPtr RobotsCache::download(const Url& url) {
    fetches_.fetch_add(1, std::memory_order_relaxed);
    const FetchResult r = fetcher_.fetch(url.origin() + "/robots.txt", Resource::Robots);
    if (r.ok()) {
        auto rules = RobotsRules::parse(r.body, userAgent_);
        DC_DEBUG("robots.txt for " << url.domain() << ": " << rules.ruleCount() << " rules");
        return std::make_shared<const RobotsRules>(std::move(rules));
    }
    // RFC 9309: 4xx ("unavailable") => no restrictions; 5xx / network
    // failure ("unreachable") => assume complete disallow, to stay polite.
    if (r.status >= 400 && r.status < 500)
        return std::make_shared<const RobotsRules>(RobotsRules::allowAll());
    DC_WARN("robots.txt unreachable for " << url.domain() << " (" << r.error
            << "), disallowing domain");
    return std::make_shared<const RobotsRules>(RobotsRules::disallowAll());
}

RobotsCache::RulesPtr RobotsCache::rulesFor(const Url& url) {
    const std::string key = url.origin();
    std::promise<RulesPtr> promise;
    std::shared_future<RulesPtr> future;
    bool owner = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            future = promise.get_future().share();
            cache_.emplace(key, future);
            owner = true;
        } else {
            future = it->second;
        }
    }
    if (owner) {
        // Network I/O happens OUTSIDE the lock.
        try {
            promise.set_value(download(url));
        } catch (...) {
            promise.set_value(std::make_shared<const RobotsRules>(RobotsRules::allowAll()));
        }
    }
    return future.get(); // blocks only if another thread is still downloading
}

bool RobotsCache::isAllowed(const Url& url) {
    if (!enabled_) return true;
    return rulesFor(url)->isAllowed(url.pathAndQuery());
}

} // namespace dc
