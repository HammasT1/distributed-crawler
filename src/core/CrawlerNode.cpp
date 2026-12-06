#include "core/CrawlerNode.hpp"

#include "concurrency/ShardedHashSet.hpp"
#include "concurrency/TsanOmpSync.hpp"
#include "io/Logger.hpp"

#include <algorithm>
#include <chrono>
#include <omp.h>

namespace dc {
namespace {
using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}
} // namespace

CrawlerNode::CrawlerNode(const Config& config, int rank, int numRanks, Components parts)
    : config_(config),
      rank_(rank),
      numRanks_(numRanks),
      threads_(std::max(1, config.threads)),
      fetcher_(std::move(parts.fetcher)),
      extractor_(std::move(parts.extractor)),
      visited_(std::move(parts.visited)),
      sentCache_(config.dedupOutgoing && numRanks > 1
                     ? std::make_unique<ShardedHashSet>(config.visitedShards)
                     : nullptr),
      partitioner_(numRanks, config.partition),
      robots_(*fetcher_, config.userAgent, config.respectRobots),
      rateLimiter_(std::chrono::milliseconds(config.politenessDelayMs)),
      metrics_(rank, threads_),
      writer_(config.outputDir, rank, config.writeResults) {}

CrawlerNode::~CrawlerNode() = default;

bool CrawlerNode::inScope(const Url& url) const {
    if (config_.allowedDomains.empty()) return true;
    const std::string domain = url.domain();
    const std::string& host = url.host();
    for (const auto& allowed : config_.allowedDomains) {
        if (allowed == domain || allowed == host) return true;
        // subdomains: "docs.example.com" is allowed by "example.com"
        if (host.size() > allowed.size() &&
            host.compare(host.size() - allowed.size(), allowed.size(), allowed) == 0 &&
            host[host.size() - allowed.size() - 1] == '.')
            return true;
    }
    return false;
}

std::size_t CrawlerNode::accept(std::vector<UrlItem> items) {
    std::vector<UrlItem> fresh;
    fresh.reserve(items.size());
    for (auto& it : items) {
        const auto url = normalizer_.normalize(it.url);
        if (!url || !inScope(*url) || it.depth > config_.maxDepth) continue;
        it.url = url->toString();
        // The OWNER's visited set is the single source of truth for a URL, so
        // a URL discovered concurrently by several ranks is enqueued only once.
        if (visited_->insert(it.url)) fresh.push_back(std::move(it));
    }
    const std::size_t n = fresh.size();
    metrics_.rank().urlsAccepted += static_cast<double>(n);
    frontier_.pushMany(std::move(fresh));
    return n;
}

std::uint64_t CrawlerNode::pagesCrawled() const {
    std::uint64_t n = 0;
    for (int t = 0; t < metrics_.threadCount(); ++t) n += metrics_.thread(t).pages;
    return n;
}

RankMetrics CrawlerNode::summary() const {
    RankMetrics r = metrics_.summary();
    r.visitedSize = static_cast<double>(visited_->size());
    r.visitedBytes = static_cast<double>(visited_->memoryBytes());
    r.robotsFetches = static_cast<double>(robots_.fetchCount());
    r.frontierLeft = static_cast<double>(frontier_.size());
    return r;
}

void CrawlerNode::processUrl(const UrlItem& item, int tid, Outboxes& outbox) {
    ThreadMetrics& tm = metrics_.thread(tid); // this thread's private counters
    ++tm.pages;

    PageRecord rec;
    rec.url = rec.finalUrl = item.url;
    rec.depth = item.depth;
    rec.rank = rank_;
    rec.thread = tid;

    const auto url = Url::parse(item.url);
    if (!url) {
        ++tm.errors;
        rec.error = "malformed-url";
        writer_.writePage(rec);
        return;
    }

    // ---- politeness: robots.txt + per-domain delay
    if (config_.respectRobots) {
        const auto rules = robots_.rulesFor(*url);
        if (const auto delay = rules->crawlDelaySeconds())
            rateLimiter_.setDomainDelay(url->domain(),
                std::chrono::milliseconds(static_cast<long>(*delay * 1000.0)));
        if (!rules->isAllowed(url->pathAndQuery())) {
            ++tm.robotsBlocked;
            rec.error = "robots-disallowed";
            writer_.writePage(rec);
            return;
        }
    }
    tm.politenessMs += rateLimiter_.acquire(url->domain());

    // ---- fetch
    FetchResult res = fetcher_->fetch(item.url, Resource::Page);
    tm.fetchMs += res.elapsedMs;
    tm.bytes += res.bytes;
    rec.status = res.status;
    rec.finalUrl = res.effectiveUrl;
    rec.bytes = res.bytes;
    rec.fetchMs = res.elapsedMs;
    rec.contentType = res.contentType;

    if (res.error == "non-html" || (res.ok() && !res.isHtml())) {
        ++tm.nonHtml;
        rec.error = "non-html";
        writer_.writePage(rec);
        return;
    }
    if (!res.ok()) {
        ++tm.errors;
        rec.error = res.error;
        DC_DEBUG("fetch failed " << item.url << ": " << res.error);
        writer_.writePage(rec);
        return;
    }

    // ---- redirects: the final URL is a different page identity, and only
    // its OWNER may decide whether it was already crawled.
    //  * owned here  -> test-and-insert in our visited set; if already seen,
    //                   this response is a duplicate and is not processed;
    //  * owned elsewhere (possible with URL partitioning or cross-domain
    //    redirects) -> forward the final URL to its owner like any discovered
    //    link and stop. Processing it here could crawl the page twice, because
    //    we cannot see the owner's visited set.
    std::optional<Url> base = Url::parse(res.effectiveUrl);
    if (!base) base = url;
    if (res.effectiveUrl != item.url) {
        const auto finalUrl = normalizer_.normalize(res.effectiveUrl);
        if (!finalUrl || !inScope(*finalUrl)) {
            ++tm.duplicates;
            rec.error = "redirect-out-of-scope";
            writer_.writePage(rec);
            return;
        }
        std::string finalStr = finalUrl->toString();
        const int owner = partitioner_.owner(*finalUrl);
        if (owner != rank_) {
            if (!sentCache_ || sentCache_->insert(finalStr))
                outbox[static_cast<std::size_t>(owner)].push_back({std::move(finalStr), item.depth});
            ++tm.duplicates;
            rec.error = "redirect-forwarded";
            writer_.writePage(rec);
            return;
        }
        if (!visited_->insert(finalStr)) {
            ++tm.duplicates;
            rec.error = "duplicate-after-redirect";
            writer_.writePage(rec);
            return;
        }
    }

    // ---- parse + route links
    const auto t0 = Clock::now();
    const ExtractResult ex = extractor_->extract(res.body);
    if (!ex.baseHref.empty())
        if (auto b = normalizer_.resolve(*base, ex.baseHref)) base = std::move(b);
    ++tm.pagesOk;
    rec.title = ex.title;

    std::vector<std::string> targets;
    targets.reserve(ex.links.size());
    const int childDepth = item.depth + 1;
    for (const auto& href : ex.links) {
        ++tm.linksFound;
        const auto target = normalizer_.resolve(*base, href);
        if (!target) {
            ++tm.linksMalformed; // mailto:, javascript:, garbage
            continue;
        }
        std::string s = target->toString();
        if (s == item.url) continue; // self-link (e.g. "#top")
        targets.push_back(s);
        if (childDepth > config_.maxDepth || !inScope(*target)) continue;

        const int owner = partitioner_.owner(*target);
        if (owner == rank_) {
            // visited->insert is an atomic test-and-set: exactly one thread wins.
            if (visited_->insert(s)) {
                frontier_.push({std::move(s), childDepth});
                ++tm.linksLocal;
            }
        } else {
            // Optional sender-side cache: do not send the same URL to the same
            // owner twice. Saves communication volume; the owner would drop it anyway.
            if (sentCache_ && !sentCache_->insert(s)) continue;
            outbox[static_cast<std::size_t>(owner)].push_back({std::move(s), childDepth});
            ++tm.linksRemote;
        }
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    tm.parseMs += msSince(t0);

    rec.outlinks = targets.size();
    writer_.writePage(rec);
    writer_.writeEdges(item.url, targets);
}

Outboxes CrawlerNode::crawlRound(std::size_t budget) {
    const auto roundStart = Clock::now();
    frontier_.beginRound(budget);

    // One outbox set PER THREAD: a thread only appends to its own vectors, so
    // routing a remote URL needs no lock or atomic at all. The master merges
    // them after the parallel region (cheap: O(#remote URLs)).
    std::vector<Outboxes> perThread(static_cast<std::size_t>(threads_),
                                    Outboxes(static_cast<std::size_t>(numRanks_)));

    // ---------------------------------------------------------------- OpenMP team
    // Each thread runs a pop -> fetch -> parse -> route loop on the SHARED
    // frontier (dynamic work distribution: a thread that gets fast pages simply
    // takes more of them - better than a static split of URLs, since fetch
    // latency varies a lot). Shared state and how it is protected:
    //   frontier_     mutex + condition variable (Frontier)
    //   visited_      sharded locks / lock-free atomics (IVisitedSet)
    //   robots_       mutex + shared_future single-flight (RobotsCache)
    //   rateLimiter_  mutex, released before sleeping (DomainRateLimiter)
    //   writer_       mutex around stream writes (ResultWriter)
    //   metrics       per-thread padded structs, no sharing (ThreadMetrics)
    //   outboxes      per-thread, no sharing (perThread above)
    // `if(threads_ > 1)`: sequential mode runs the very same code without
    // creating a team, so it is a fair baseline for speedup measurements.
    TsanOmpSync::beforeFork(); // no-op except in ThreadSanitizer builds (see header)
#pragma omp parallel num_threads(threads_) if (threads_ > 1) default(none) shared(perThread)
    {
        TsanOmpSync::workerStart();
        const int tid = omp_get_thread_num();
        ThreadMetrics& tm = metrics_.thread(tid);
        Outboxes& myOutbox = perThread[static_cast<std::size_t>(tid)];
        const auto t0 = Clock::now();
        double busy = 0.0;

        while (auto item = frontier_.pop()) {
            const auto b0 = Clock::now();
            // An exception must never escape an OpenMP structured block
            // (that calls std::terminate), and taskDone() must ALWAYS run,
            // or the other threads would wait for this item forever.
            try {
                processUrl(*item, tid, myOutbox);
            } catch (const std::exception& e) {
                ++tm.errors;
                DC_ERROR("unexpected error on " << item->url << ": " << e.what());
            }
            frontier_.taskDone();
            busy += msSince(b0);
        }
        // Wait for the whole team so that "idle" also includes the time this
        // thread waited for slower threads (load imbalance inside the rank).
#pragma omp barrier
        tm.busyMs += busy;
        tm.idleMs += msSince(t0) - busy;
        TsanOmpSync::workerEnd();
    } // implicit barrier: all per-thread writes are visible to the master below
    TsanOmpSync::afterJoin();

    Outboxes out(static_cast<std::size_t>(numRanks_));
    for (auto& ob : perThread)
        for (std::size_t r = 0; r < ob.size(); ++r)
            for (auto& item : ob[r]) out[r].push_back(std::move(item));

    metrics_.rank().crawlMs += msSince(roundStart);
    metrics_.rank().rounds += 1;
    return out;
}

} // namespace dc
