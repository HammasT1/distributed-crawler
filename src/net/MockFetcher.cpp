#include "net/MockFetcher.hpp"

#include "core/Hash.hpp"
#include "core/Url.hpp"

#include <chrono>
#include <thread>

namespace dc {

MockFetcher::MockFetcher(std::size_t pages, std::size_t domains, std::size_t links,
                         int latencyMinMs, int latencyMaxMs)
    : pages_(pages), domains_(domains == 0 ? 1 : domains), links_(links),
      latMin_(latencyMinMs), latMax_(latencyMaxMs) {}

std::string MockFetcher::domainName(std::size_t d) { return "mock" + std::to_string(d) + ".test"; }

std::string MockFetcher::pageUrl(std::size_t i) const {
    return "http://" + domainName(i % domains_) + "/p" + std::to_string(i) + ".html";
}

std::optional<std::size_t> MockFetcher::pageIndex(const std::string& host,
                                                  const std::string& path) const {
    if (path.size() < 7 || path.compare(0, 2, "/p") != 0 ||
        path.compare(path.size() - 5, 5, ".html") != 0)
        return std::nullopt;
    const std::string num = path.substr(2, path.size() - 7);
    if (num.empty() || num.find_first_not_of("0123456789") != std::string::npos || num.size() > 9)
        return std::nullopt;
    const std::size_t i = std::stoul(num);
    if (i >= pages_ || host != domainName(i % domains_)) return std::nullopt;
    return i;
}

std::string MockFetcher::renderPage(std::size_t i) const {
    std::string html = "<!DOCTYPE html><html><head><title>Page " + std::to_string(i) +
                       "</title></head><body><h1>Page " + std::to_string(i) + "</h1>\n";
    auto link = [&](const std::string& href) { html += "<a href=\"" + href + "\">link</a>\n"; };
    for (std::size_t c = 2 * i + 1; c <= 2 * i + 2; ++c)
        if (c < pages_) link(pageUrl(c));
    for (std::size_t k = 2; k < links_; ++k)
        link(pageUrl(mix64(i * 1000003ULL + k) % pages_));
    // Same-domain relative links exercise URL resolution.
    if (i % 10 == 0) link("/private/secret" + std::to_string(i) + ".html");
    if (i % 13 == 0) link("file" + std::to_string(i) + ".pdf");
    if (i % 29 == 0) link("/missing" + std::to_string(i) + ".html");
    link("#top");
    link("mailto:admin@" + domainName(i % domains_));
    html += "</body></html>\n";
    return html;
}

FetchResult MockFetcher::fetch(const std::string& url, Resource /*kind*/) {
    FetchResult r;
    r.effectiveUrl = url;
    if (latMax_ > 0) {
        const auto span = static_cast<std::uint64_t>(latMax_ - latMin_ + 1);
        const auto ms = latMin_ + static_cast<int>(mix64(fnv1a64(url)) % span);
        const auto t0 = std::chrono::steady_clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        r.elapsedMs = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0).count();
    }
    const auto u = Url::parse(url);
    if (!u) {
        r.error = "malformed-url";
        return r;
    }
    const std::string& path = u->path();
    if (path == "/robots.txt") {
        r.status = 200;
        r.contentType = "text/plain";
        r.body = "User-agent: *\nDisallow: /private/\n";
    } else if (path.size() > 4 && path.compare(path.size() - 4, 4, ".pdf") == 0) {
        r.status = 200;
        r.contentType = "application/pdf";
        r.error = "non-html";
        r.bytes = 1024;
        return r;
    } else if (const auto idx = pageIndex(u->host(), path)) {
        r.status = 200;
        r.contentType = "text/html; charset=utf-8";
        r.body = renderPage(*idx);
    } else {
        r.status = 404;
        r.contentType = "text/html";
        r.body = "<html><body>Not found</body></html>";
        r.error = "http-404";
    }
    r.bytes = r.body.size();
    return r;
}

} // namespace dc
