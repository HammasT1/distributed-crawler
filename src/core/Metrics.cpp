#include "core/Metrics.hpp"

#include <nlohmann/json.hpp>

namespace dc {

std::vector<double> RankMetrics::pack() const {
    std::vector<double> v;
    v.reserve(kFieldCount);
#define DC_PACK(name) v.push_back(name);
    DC_RANK_METRIC_FIELDS(DC_PACK)
#undef DC_PACK
    return v;
}

RankMetrics RankMetrics::unpack(const double* data) {
    RankMetrics m;
    std::size_t i = 0;
#define DC_UNPACK(name) m.name = data[i++];
    DC_RANK_METRIC_FIELDS(DC_UNPACK)
#undef DC_UNPACK
    return m;
}

nlohmann::json RankMetrics::toJson() const {
    nlohmann::json j;
#define DC_JSON(name) j[#name] = name;
    DC_RANK_METRIC_FIELDS(DC_JSON)
#undef DC_JSON
    return j;
}

Metrics::Metrics(int rank, int threads) : perThread_(static_cast<std::size_t>(threads)) {
    rank_.rank = rank;
    rank_.threads = threads;
}

RankMetrics Metrics::summary() const {
    RankMetrics r = rank_;
    // Thread-level fields start from 0 (they are only accumulated here).
    r.pages = r.pagesOk = r.bytes = r.errors = r.nonHtml = r.robotsBlocked = r.duplicates = 0;
    r.linksFound = r.linksMalformed = r.linksLocal = r.linksRemote = 0;
    r.fetchMs = r.parseMs = r.politenessMs = r.busyMs = r.idleMs = 0;
    for (const auto& t : perThread_) {
        r.pages += static_cast<double>(t.pages);
        r.pagesOk += static_cast<double>(t.pagesOk);
        r.bytes += static_cast<double>(t.bytes);
        r.errors += static_cast<double>(t.errors);
        r.nonHtml += static_cast<double>(t.nonHtml);
        r.robotsBlocked += static_cast<double>(t.robotsBlocked);
        r.duplicates += static_cast<double>(t.duplicates);
        r.linksFound += static_cast<double>(t.linksFound);
        r.linksMalformed += static_cast<double>(t.linksMalformed);
        r.linksLocal += static_cast<double>(t.linksLocal);
        r.linksRemote += static_cast<double>(t.linksRemote);
        r.fetchMs += t.fetchMs;
        r.parseMs += t.parseMs;
        r.politenessMs += t.politenessMs;
        r.busyMs += t.busyMs;
        r.idleMs += t.idleMs;
    }
    return r;
}

nlohmann::json Metrics::perThreadJson() const {
    nlohmann::json arr = nlohmann::json::array();
    for (std::size_t i = 0; i < perThread_.size(); ++i) {
        const auto& t = perThread_[i];
        arr.push_back({{"thread", i}, {"pages", t.pages}, {"bytes", t.bytes},
                       {"errors", t.errors}, {"fetch_ms", t.fetchMs}, {"parse_ms", t.parseMs},
                       {"politeness_ms", t.politenessMs}, {"busy_ms", t.busyMs},
                       {"idle_ms", t.idleMs}});
    }
    return arr;
}

} // namespace dc
