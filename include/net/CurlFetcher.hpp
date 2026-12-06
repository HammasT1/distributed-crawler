#pragma once
#include "net/IFetcher.hpp"

#include <memory>
#include <mutex>
#include <vector>

namespace dc {

/// RAII guard for curl_global_init / curl_global_cleanup. Create exactly one
/// in main() *before* any threads start: curl_global_init is not thread-safe.
class CurlGlobal {
public:
    CurlGlobal();
    ~CurlGlobal();
    CurlGlobal(const CurlGlobal&) = delete;
    CurlGlobal& operator=(const CurlGlobal&) = delete;
};

/// libcurl-based fetcher.
///
/// Thread-safety: a CURL easy handle must never be used by two threads at the
/// same time. Instead of creating a handle per request (slow: no connection
/// reuse) or one per thread via thread_local (lifetime tied to OpenMP's pool
/// threads, which outlive this object), we keep a small *pool* of handles:
/// a thread borrows one under a mutex, uses it without any lock, and returns
/// it. The lock is held only for a vector push/pop, so contention is minimal,
/// and keep-alive connections are reused across requests.
class CurlFetcher final : public IFetcher {
public:
    struct Options {
        std::string userAgent;
        long timeoutMs = 10000;
        long connectTimeoutMs = 3000;
        long maxRedirects = 5;
        std::size_t maxBodyBytes = 2 * 1024 * 1024;
    };

    explicit CurlFetcher(Options opts);
    ~CurlFetcher() override;

    FetchResult fetch(const std::string& url, Resource kind) override;
    std::string name() const override { return "curl"; }

private:
    struct HandleDeleter { void operator()(void* h) const noexcept; };
    using Handle = std::unique_ptr<void, HandleDeleter>;

    Handle acquire();
    void   release(Handle h);

    Options             opts_;
    std::mutex          poolMutex_;
    std::vector<Handle> pool_;
};

} // namespace dc
