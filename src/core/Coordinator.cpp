#include "core/Coordinator.hpp"

#include "core/UrlNormalizer.hpp"
#include "io/Logger.hpp"
#include "io/ResultWriter.hpp"
#include "mpi/Partitioner.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

namespace dc {

std::optional<Config> Coordinator::loadConfig(int argc, char** argv, int& exitCode) {
    // Message format: "OK:<json>", "HELP:" or "ERR:<message>".
    std::string msg;
    if (comm_.rank() == 0) {
        try {
            bool help = false;
            Config c = Config::fromArgs(argc, argv, help);
            if (help) {
                msg = "HELP:";
            } else {
                c.validate();
                const int p = comm_.size();
                if ((c.mode == Mode::Sequential || c.mode == Mode::OpenMP) && p != 1)
                    throw std::invalid_argument("mode '" + toString(c.mode) +
                                                "' runs on 1 process; use --mode mpi|hybrid with mpirun -np " +
                                                std::to_string(p));
                msg = "OK:" + c.toJson().dump();
            }
        } catch (const std::exception& e) {
            msg = std::string("ERR:") + e.what();
        }
    }
    comm_.broadcast(msg, 0);

    if (msg.rfind("OK:", 0) == 0) {
        exitCode = 0;
        return Config::fromJson(nlohmann::json::parse(msg.substr(3)));
    }
    if (msg.rfind("HELP:", 0) == 0) {
        if (comm_.rank() == 0) std::cout << Config::usage();
        exitCode = 0;
    } else {
        if (comm_.rank() == 0) std::cerr << "error: " << msg.substr(4) << "\n\n" << Config::usage();
        exitCode = 2;
    }
    return std::nullopt;
}

Outboxes Coordinator::seedOutboxes(const Config& cfg) const {
    Outboxes out(static_cast<std::size_t>(comm_.size()));
    if (comm_.rank() != 0) return out;
    const UrlNormalizer norm;
    const Partitioner part(comm_.size(), cfg.partition);
    for (const auto& s : cfg.seeds) {
        const auto u = norm.normalize(s);
        if (!u) {
            DC_WARN("ignoring malformed seed URL: " << s);
            continue;
        }
        out[static_cast<std::size_t>(part.owner(*u))].push_back({u->toString(), 0});
    }
    return out;
}

void Coordinator::finish(const Config& cfg, CrawlerNode& node, double elapsedSec) {
    RankMetrics mine = node.summary();
    mine.wallMs = elapsedSec * 1000.0;
    const std::vector<double> packed = mine.pack();

    // Per-rank detail for load-balance analysis + global totals.
    const std::vector<double> all = comm_.gather(packed);
    const std::vector<double> totalsVec = comm_.reduceSum(packed);

    // Every rank must have flushed its result files before rank 0 merges them.
    node.writer().flush();
    comm_.barrier();
    if (comm_.rank() != 0) return;

    if (cfg.writeResults) ResultWriter::merge(cfg.outputDir, comm_.size());

    std::vector<RankMetrics> ranks;
    for (int r = 0; r < comm_.size(); ++r)
        ranks.push_back(RankMetrics::unpack(all.data() + static_cast<std::size_t>(r) * RankMetrics::kFieldCount));
    const RankMetrics tot = RankMetrics::unpack(totalsVec.data());

    double maxPages = 0, maxSync = 0;
    for (const auto& r : ranks) {
        maxPages = std::max(maxPages, r.pages);
        maxSync = std::max(maxSync, r.syncWaitMs);
    }
    const double meanPages = tot.pages / static_cast<double>(comm_.size());
    const double imbalance = meanPages > 0 ? maxPages / meanPages : 1.0;
    const double workers = tot.threads; // sum of threads over ranks
    const double teamMs = elapsedSec * 1000.0 * workers;

    nlohmann::json j;
    j["mode"] = toString(cfg.mode);
    j["ranks"] = comm_.size();
    j["threads"] = cfg.threads;
    j["workers"] = workers;
    j["fetcher"] = toString(cfg.fetcher);
    j["extractor"] = toString(cfg.extractor);
    j["visited"] = toString(cfg.visited);
    j["partition"] = toString(cfg.partition);
    j["pages_per_round"] = cfg.pagesPerRound;
    j["elapsed_s"] = elapsedSec;
    j["pages"] = tot.pages;
    j["pages_ok"] = tot.pagesOk;
    j["errors"] = tot.errors;
    j["non_html"] = tot.nonHtml;
    j["robots_blocked"] = tot.robotsBlocked;
    j["duplicates"] = tot.duplicates;
    j["bytes"] = tot.bytes;
    j["pages_per_sec"] = elapsedSec > 0 ? tot.pages / elapsedSec : 0.0;
    j["urls_sent"] = tot.urlsSent;
    j["bytes_sent"] = tot.bytesSent;
    j["messages_sent"] = tot.messagesSent;
    j["rounds"] = ranks.front().rounds;
    j["load_imbalance"] = imbalance;
    j["thread_idle_ms"] = tot.idleMs;
    j["thread_busy_ms"] = tot.busyMs;
    j["thread_idle_frac"] = teamMs > 0 ? tot.idleMs / teamMs : 0.0;
    j["sync_wait_ms_max"] = maxSync;
    j["comm_ms_total"] = tot.commMs;
    j["visited_bytes"] = tot.visitedBytes;
    j["visited_size"] = tot.visitedSize;
    j["fetch_ms_total"] = tot.fetchMs;
    j["parse_ms_total"] = tot.parseMs;
    j["politeness_ms_total"] = tot.politenessMs;
    j["per_rank"] = nlohmann::json::array();
    for (const auto& r : ranks) j["per_rank"].push_back(r.toJson());
    j["config"] = cfg.toJson();

    std::ofstream(cfg.outputDir + "/summary.json") << j.dump(2) << '\n';

    // Human-readable report.
    std::printf("\n=== Crawl summary: mode=%s ranks=%d threads/rank=%d ===\n",
                toString(cfg.mode).c_str(), comm_.size(), cfg.threads);
    std::printf("%4s %8s %8s %7s %7s %9s %9s %9s %9s %9s\n", "rank", "pages", "ok", "errors",
                "robots", "sent", "recv", "busy_s", "idle_s", "sync_s");
    for (const auto& r : ranks)
        std::printf("%4d %8.0f %8.0f %7.0f %7.0f %9.0f %9.0f %9.2f %9.2f %9.2f\n",
                    static_cast<int>(r.rank), r.pages, r.pagesOk, r.errors, r.robotsBlocked,
                    r.urlsSent, r.urlsReceived, r.busyMs / 1000, r.idleMs / 1000, r.syncWaitMs / 1000);
    std::printf("total: %.0f pages (%.0f ok) in %.3f s = %.1f pages/s | %.2f MB downloaded\n",
                tot.pages, tot.pagesOk, elapsedSec, j["pages_per_sec"].get<double>(), tot.bytes / 1e6);
    std::printf("comm : %.0f URLs in %.0f batches (%.1f KB) over %.0f rounds | load imbalance (max/mean) %.3f\n",
                tot.urlsSent, tot.messagesSent, tot.bytesSent / 1024, ranks.front().rounds, imbalance);
    std::printf("results: %s/{pages.jsonl,edges.csv,summary.json}\n", cfg.outputDir.c_str());
    std::fflush(stdout);
}

} // namespace dc
