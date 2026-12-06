#include "core/ComponentFactory.hpp"

#include "concurrency/BloomFilter.hpp"
#include "concurrency/ShardedHashSet.hpp"
#include "net/CurlFetcher.hpp"
#include "net/MockFetcher.hpp"
#include "parse/GumboLinkExtractor.hpp"
#include "parse/RegexLinkExtractor.hpp"

namespace dc {

std::unique_ptr<IFetcher> ComponentFactory::makeFetcher(const Config& c) {
    if (c.fetcher == FetcherKind::Mock)
        return std::make_unique<MockFetcher>(c.mockPages, c.mockDomains, c.mockLinks,
                                             c.mockLatencyMinMs, c.mockLatencyMaxMs);
    CurlFetcher::Options o;
    o.userAgent = c.userAgent;
    o.timeoutMs = c.timeoutMs;
    o.connectTimeoutMs = c.connectTimeoutMs;
    o.maxRedirects = c.maxRedirects;
    o.maxBodyBytes = c.maxBodyBytes;
    return std::make_unique<CurlFetcher>(o);
}

std::unique_ptr<ILinkExtractor> ComponentFactory::makeExtractor(const Config& c) {
    if (c.extractor == ExtractorKind::Regex) return std::make_unique<RegexLinkExtractor>();
    return std::make_unique<GumboLinkExtractor>();
}

std::unique_ptr<IVisitedSet> ComponentFactory::makeVisitedSet(const Config& c) {
    if (c.visited == VisitedKind::Bloom)
        return std::make_unique<BloomFilter>(c.bloomExpected, c.bloomFpRate);
    return std::make_unique<ShardedHashSet>(c.visitedShards);
}

} // namespace dc
