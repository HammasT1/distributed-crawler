#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace dc {

enum class Mode          { Sequential, OpenMP, MPI, Hybrid };
enum class FetcherKind   { Curl, Mock };
enum class ExtractorKind { Gumbo, Regex };
enum class VisitedKind   { Sharded, Bloom };
enum class PartitionKind { Domain, Url };

std::string toString(Mode m);
std::string toString(FetcherKind k);
std::string toString(ExtractorKind k);
std::string toString(VisitedKind k);
std::string toString(PartitionKind k);

/// All run-time settings. Loaded from a JSON file and then overridden by CLI
/// flags. In MPI runs only rank 0 parses this; it is then serialised to JSON
/// and broadcast (see Coordinator) so every rank runs with identical settings.
class Config {
public:
    // --- execution
    Mode          mode      = Mode::Sequential;
    int           threads   = 1;
    // --- crawl scope
    std::vector<std::string> seeds;
    std::vector<std::string> allowedDomains;   ///< empty = all domains allowed
    int           maxDepth  = 3;
    std::size_t   maxPages  = 1000;
    std::size_t   pagesPerRound = 256;         ///< per-rank page budget per BSP round (0 = unlimited)
    // --- politeness
    std::string   userAgent = "PDC-DistributedCrawler/1.0 (+student project)";
    bool          respectRobots = true;
    int           politenessDelayMs = 0;       ///< minimum gap between requests to one domain
    // --- networking
    long          timeoutMs = 10000;
    long          connectTimeoutMs = 3000;
    long          maxRedirects = 5;
    std::size_t   maxBodyBytes = 2 * 1024 * 1024;
    // --- components (polymorphic choices)
    FetcherKind   fetcher   = FetcherKind::Curl;
    ExtractorKind extractor = ExtractorKind::Gumbo;
    VisitedKind   visited   = VisitedKind::Sharded;
    PartitionKind partition = PartitionKind::Domain;
    std::size_t   visitedShards = 64;
    std::size_t   bloomExpected = 1'000'000;
    double        bloomFpRate   = 0.001;
    bool          dedupOutgoing = true;        ///< remember URLs already sent to other ranks
    // --- mock fetcher (deterministic in-process synthetic web)
    std::size_t   mockPages   = 1000;
    std::size_t   mockDomains = 8;
    std::size_t   mockLinks   = 8;
    int           mockLatencyMinMs = 0;
    int           mockLatencyMaxMs = 0;
    // --- output
    std::string   outputDir = "output";
    std::string   logLevel  = "info";
    bool          writeResults = true;

    static Config fromJson(const nlohmann::json& j);
    static Config fromFile(const std::string& path);
    nlohmann::json toJson() const;

    /// Parse argv: --config FILE first, then every other flag overrides.
    /// Throws std::invalid_argument on bad input. Sets `helpRequested`.
    static Config fromArgs(int argc, const char* const* argv, bool& helpRequested);
    static std::string usage();

    /// Throws std::invalid_argument if settings are inconsistent.
    void validate() const;
};

} // namespace dc
