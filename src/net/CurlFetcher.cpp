#include "net/CurlFetcher.hpp"

#include <chrono>
#include <stdexcept>
#include <curl/curl.h>

namespace dc {

CurlGlobal::CurlGlobal() {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        throw std::runtime_error("curl_global_init failed");
}
CurlGlobal::~CurlGlobal() { curl_global_cleanup(); }

void CurlFetcher::HandleDeleter::operator()(void* h) const noexcept {
    curl_easy_cleanup(static_cast<CURL*>(h));
}

namespace {

/// Per-request state handed to libcurl's write callback.
struct WriteCtx {
    CURL*        curl = nullptr;
    FetchResult* result = nullptr;
    std::size_t  maxBytes = 0;
    bool         htmlOnly = true;
    bool         checkedType = false;
    bool         abortedNonHtml = false;
    bool         abortedTooLarge = false;
};

std::size_t onWrite(char* data, std::size_t size, std::size_t nmemb, void* userp) {
    auto* ctx = static_cast<WriteCtx*>(userp);
    const std::size_t n = size * nmemb;

    // On the first body chunk the headers are complete, so Content-Type is known.
    // Abort non-HTML downloads (images, PDFs, ...) early instead of wasting bandwidth.
    if (ctx->htmlOnly && !ctx->checkedType) {
        ctx->checkedType = true;
        char* ct = nullptr;
        curl_easy_getinfo(ctx->curl, CURLINFO_CONTENT_TYPE, &ct);
        long code = 0;
        curl_easy_getinfo(ctx->curl, CURLINFO_RESPONSE_CODE, &code);
        const std::string type = ct ? ct : "";
        const bool html = type.empty() || type.find("text/html") != std::string::npos ||
                          type.find("application/xhtml") != std::string::npos;
        if (!html && code >= 200 && code < 300) {
            ctx->abortedNonHtml = true;
            ctx->result->bytes += n;
            return 0; // returning less than n aborts the transfer (CURLE_WRITE_ERROR)
        }
    }
    if (ctx->result->body.size() + n > ctx->maxBytes) {
        ctx->abortedTooLarge = true;
        return 0;
    }
    ctx->result->body.append(data, n);
    ctx->result->bytes += n;
    return n;
}

} // namespace

CurlFetcher::CurlFetcher(Options opts) : opts_(std::move(opts)) {}
CurlFetcher::~CurlFetcher() = default;

CurlFetcher::Handle CurlFetcher::acquire() {
    {
        std::lock_guard<std::mutex> lock(poolMutex_);
        if (!pool_.empty()) {
            Handle h = std::move(pool_.back());
            pool_.pop_back();
            return h;
        }
    }
    // Created outside the lock: curl_easy_init can be slow-ish.
    Handle h(curl_easy_init());
    if (!h) throw std::runtime_error("curl_easy_init failed");
    return h;
}

void CurlFetcher::release(Handle h) {
    std::lock_guard<std::mutex> lock(poolMutex_);
    pool_.push_back(std::move(h));
}

FetchResult CurlFetcher::fetch(const std::string& url, Resource kind) {
    FetchResult r;
    r.effectiveUrl = url;
    Handle handle = acquire();
    CURL* c = static_cast<CURL*>(handle.get());
    curl_easy_reset(c); // clears options but keeps the connection cache (keep-alive)

    WriteCtx ctx;
    ctx.curl = c;
    ctx.result = &r;
    ctx.maxBytes = opts_.maxBodyBytes;
    ctx.htmlOnly = (kind == Resource::Page);

    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, opts_.userAgent.c_str());
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, opts_.maxRedirects);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, opts_.timeoutMs);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, opts_.connectTimeoutMs);
    // MUST be set in multi-threaded programs: otherwise libcurl uses signals
    // (SIGALRM) for DNS timeouts, which are process-wide and not thread-safe.
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, ""); // accept gzip/br, auto-decode
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onWrite);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &ctx);

    const auto t0 = std::chrono::steady_clock::now();
    const CURLcode rc = curl_easy_perform(c);
    r.elapsedMs = std::chrono::duration<double, std::milli>(
                      std::chrono::steady_clock::now() - t0).count();

    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &r.status);
    curl_easy_getinfo(c, CURLINFO_REDIRECT_COUNT, &r.redirects);
    char* eff = nullptr;
    if (curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &eff) == CURLE_OK && eff) r.effectiveUrl = eff;
    char* ct = nullptr;
    if (curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &ct) == CURLE_OK && ct) r.contentType = ct;

    if (ctx.abortedNonHtml) {
        r.error = "non-html";
        r.body.clear();
    } else if (ctx.abortedTooLarge) {
        r.error = "too-large";
    } else if (rc != CURLE_OK) {
        r.error = curl_easy_strerror(rc); // timeout, DNS failure, too many redirects, ...
    } else if (r.status < 200 || r.status >= 300) {
        r.error = "http-" + std::to_string(r.status);
    }
    release(std::move(handle));
    return r;
}

} // namespace dc
