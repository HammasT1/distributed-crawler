#include "core/Config.hpp"

#include <fstream>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace dc {
namespace {

template <typename E, std::size_t N>
E parseEnum(const std::string& s, const std::pair<const char*, E> (&table)[N], const char* what) {
    for (const auto& [name, value] : table)
        if (s == name) return value;
    throw std::invalid_argument(std::string("invalid ") + what + ": '" + s + "'");
}

constexpr std::pair<const char*, Mode> kModes[] = {
    {"sequential", Mode::Sequential}, {"openmp", Mode::OpenMP},
    {"mpi", Mode::MPI}, {"hybrid", Mode::Hybrid}};
constexpr std::pair<const char*, FetcherKind> kFetchers[] = {
    {"curl", FetcherKind::Curl}, {"mock", FetcherKind::Mock}};
constexpr std::pair<const char*, ExtractorKind> kExtractors[] = {
    {"gumbo", ExtractorKind::Gumbo}, {"regex", ExtractorKind::Regex}};
constexpr std::pair<const char*, VisitedKind> kVisited[] = {
    {"sharded", VisitedKind::Sharded}, {"bloom", VisitedKind::Bloom}};
constexpr std::pair<const char*, PartitionKind> kPartitions[] = {
    {"domain", PartitionKind::Domain}, {"url", PartitionKind::Url}};

template <typename E, std::size_t N>
std::string enumName(E v, const std::pair<const char*, E> (&table)[N]) {
    for (const auto& [name, value] : table)
        if (v == value) return name;
    return "?";
}

template <typename T>
void get(const nlohmann::json& j, const char* key, T& out) {
    if (j.contains(key)) out = j.at(key).get<T>();
}

} // namespace

std::string toString(Mode m)          { return enumName(m, kModes); }
std::string toString(FetcherKind k)   { return enumName(k, kFetchers); }
std::string toString(ExtractorKind k) { return enumName(k, kExtractors); }
std::string toString(VisitedKind k)   { return enumName(k, kVisited); }
std::string toString(PartitionKind k) { return enumName(k, kPartitions); }

Config Config::fromJson(const nlohmann::json& j) {
    Config c;
    if (j.contains("mode"))      c.mode      = parseEnum(j.at("mode").get<std::string>(), kModes, "mode");
    if (j.contains("fetcher"))   c.fetcher   = parseEnum(j.at("fetcher").get<std::string>(), kFetchers, "fetcher");
    if (j.contains("extractor")) c.extractor = parseEnum(j.at("extractor").get<std::string>(), kExtractors, "extractor");
    if (j.contains("visited"))   c.visited   = parseEnum(j.at("visited").get<std::string>(), kVisited, "visited");
    if (j.contains("partition")) c.partition = parseEnum(j.at("partition").get<std::string>(), kPartitions, "partition");
    get(j, "threads", c.threads);
    get(j, "seeds", c.seeds);
    get(j, "allowed_domains", c.allowedDomains);
    get(j, "max_depth", c.maxDepth);
    get(j, "max_pages", c.maxPages);
    get(j, "pages_per_round", c.pagesPerRound);
    get(j, "user_agent", c.userAgent);
    get(j, "respect_robots", c.respectRobots);
    get(j, "politeness_delay_ms", c.politenessDelayMs);
    get(j, "timeout_ms", c.timeoutMs);
    get(j, "connect_timeout_ms", c.connectTimeoutMs);
    get(j, "max_redirects", c.maxRedirects);
    get(j, "max_body_bytes", c.maxBodyBytes);
    get(j, "visited_shards", c.visitedShards);
    get(j, "bloom_expected", c.bloomExpected);
    get(j, "bloom_fp_rate", c.bloomFpRate);
    get(j, "dedup_outgoing", c.dedupOutgoing);
    get(j, "output_dir", c.outputDir);
    get(j, "log_level", c.logLevel);
    get(j, "write_results", c.writeResults);
    if (j.contains("mock")) {
        const auto& m = j.at("mock");
        get(m, "pages", c.mockPages);
        get(m, "domains", c.mockDomains);
        get(m, "links", c.mockLinks);
        get(m, "latency_min_ms", c.mockLatencyMinMs);
        get(m, "latency_max_ms", c.mockLatencyMaxMs);
    }
    return c;
}

Config Config::fromFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::invalid_argument("cannot open config file: " + path);
    nlohmann::json j;
    try {
        in >> j;
    } catch (const nlohmann::json::exception& e) {
        throw std::invalid_argument("invalid JSON in " + path + ": " + e.what());
    }
    return fromJson(j);
}

nlohmann::json Config::toJson() const {
    return {
        {"mode", toString(mode)}, {"threads", threads},
        {"seeds", seeds}, {"allowed_domains", allowedDomains},
        {"max_depth", maxDepth}, {"max_pages", maxPages}, {"pages_per_round", pagesPerRound},
        {"user_agent", userAgent}, {"respect_robots", respectRobots},
        {"politeness_delay_ms", politenessDelayMs},
        {"timeout_ms", timeoutMs}, {"connect_timeout_ms", connectTimeoutMs},
        {"max_redirects", maxRedirects}, {"max_body_bytes", maxBodyBytes},
        {"fetcher", toString(fetcher)}, {"extractor", toString(extractor)},
        {"visited", toString(visited)}, {"partition", toString(partition)},
        {"visited_shards", visitedShards}, {"bloom_expected", bloomExpected},
        {"bloom_fp_rate", bloomFpRate}, {"dedup_outgoing", dedupOutgoing},
        {"mock", {{"pages", mockPages}, {"domains", mockDomains}, {"links", mockLinks},
                  {"latency_min_ms", mockLatencyMinMs}, {"latency_max_ms", mockLatencyMaxMs}}},
        {"output_dir", outputDir}, {"log_level", logLevel}, {"write_results", writeResults},
    };
}

std::string Config::usage() {
    return
        "Usage: crawler [--config FILE] [options]\n"
        "  --mode sequential|openmp|mpi|hybrid   execution mode\n"
        "  --threads N               OpenMP threads per rank\n"
        "  --seed URL                add a seed URL (repeatable)\n"
        "  --allow DOMAIN            add an allowed domain (repeatable)\n"
        "  --max-pages N             global page limit\n"
        "  --max-depth N             maximum link depth from seeds\n"
        "  --pages-per-round N       per-rank page budget per MPI round (0 = unlimited)\n"
        "  --delay-ms N              politeness delay per domain\n"
        "  --no-robots               ignore robots.txt\n"
        "  --user-agent STR          User-Agent header\n"
        "  --timeout-ms N            total request timeout\n"
        "  --fetcher curl|mock       HTTP fetcher implementation\n"
        "  --extractor gumbo|regex   link extractor implementation\n"
        "  --visited sharded|bloom   visited-set implementation\n"
        "  --shards N                shards in the sharded visited set\n"
        "  --partition domain|url    URL -> rank ownership strategy\n"
        "  --no-dedup-outgoing       do not cache URLs already sent to other ranks\n"
        "  --mock-pages N --mock-domains N --mock-links N\n"
        "  --mock-latency MIN,MAX    simulated latency of the mock fetcher (ms)\n"
        "  --output DIR              output directory\n"
        "  --no-results              do not write per-page JSONL / edge CSV\n"
        "  --log-level debug|info|warn|error\n"
        "  --help\n";
}

Config Config::fromArgs(int argc, const char* const* argv, bool& helpRequested) {
    helpRequested = false;
    std::vector<std::string> args(argv + 1, argv + argc);

    // Pass 1: base config file (so CLI flags always win regardless of order).
    Config c;
    for (std::size_t i = 0; i < args.size(); ++i)
        if (args[i] == "--config") {
            if (i + 1 >= args.size()) throw std::invalid_argument("--config needs a value");
            c = fromFile(args[i + 1]);
        }

    // Pass 2: overrides.
    bool seedsFromCli = false, allowFromCli = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= args.size()) throw std::invalid_argument(a + " needs a value");
            return args[++i];
        };
        auto nextInt = [&]() -> long long {
            const std::string v = next();
            try {
                std::size_t pos = 0;
                const long long n = std::stoll(v, &pos);
                if (pos != v.size() || n < 0) throw std::invalid_argument(v);
                return n;
            } catch (const std::exception&) {
                throw std::invalid_argument(a + " expects a non-negative integer, got '" + v + "'");
            }
        };
        if (a == "--help" || a == "-h") helpRequested = true;
        else if (a == "--config") ++i;
        else if (a == "--mode") c.mode = parseEnum(next(), kModes, "mode");
        else if (a == "--threads") c.threads = static_cast<int>(nextInt());
        else if (a == "--seed") {
            if (!seedsFromCli) { c.seeds.clear(); seedsFromCli = true; }
            c.seeds.push_back(next());
        } else if (a == "--allow") {
            if (!allowFromCli) { c.allowedDomains.clear(); allowFromCli = true; }
            c.allowedDomains.push_back(next());
        }
        else if (a == "--max-pages") c.maxPages = static_cast<std::size_t>(nextInt());
        else if (a == "--max-depth") c.maxDepth = static_cast<int>(nextInt());
        else if (a == "--pages-per-round") c.pagesPerRound = static_cast<std::size_t>(nextInt());
        else if (a == "--delay-ms") c.politenessDelayMs = static_cast<int>(nextInt());
        else if (a == "--no-robots") c.respectRobots = false;
        else if (a == "--user-agent") c.userAgent = next();
        else if (a == "--timeout-ms") c.timeoutMs = static_cast<long>(nextInt());
        else if (a == "--fetcher") c.fetcher = parseEnum(next(), kFetchers, "fetcher");
        else if (a == "--extractor") c.extractor = parseEnum(next(), kExtractors, "extractor");
        else if (a == "--visited") c.visited = parseEnum(next(), kVisited, "visited");
        else if (a == "--shards") c.visitedShards = static_cast<std::size_t>(nextInt());
        else if (a == "--partition") c.partition = parseEnum(next(), kPartitions, "partition");
        else if (a == "--no-dedup-outgoing") c.dedupOutgoing = false;
        else if (a == "--mock-pages") c.mockPages = static_cast<std::size_t>(nextInt());
        else if (a == "--mock-domains") c.mockDomains = static_cast<std::size_t>(nextInt());
        else if (a == "--mock-links") c.mockLinks = static_cast<std::size_t>(nextInt());
        else if (a == "--mock-latency") {
            const std::string v = next();
            const auto comma = v.find(',');
            try {
                c.mockLatencyMinMs = std::stoi(v.substr(0, comma));
                c.mockLatencyMaxMs = comma == std::string::npos ? c.mockLatencyMinMs
                                                                : std::stoi(v.substr(comma + 1));
            } catch (const std::exception&) {
                throw std::invalid_argument("--mock-latency expects MIN,MAX");
            }
        }
        else if (a == "--output") c.outputDir = next();
        else if (a == "--no-results") c.writeResults = false;
        else if (a == "--log-level") c.logLevel = next();
        else throw std::invalid_argument("unknown option: " + a);
    }
    return c;
}

void Config::validate() const {
    if (threads < 1) throw std::invalid_argument("threads must be >= 1");
    if ((mode == Mode::Sequential || mode == Mode::MPI) && threads != 1)
        throw std::invalid_argument("mode '" + toString(mode) + "' requires --threads 1");
    if (seeds.empty()) throw std::invalid_argument("no seed URLs given");
    if (maxDepth < 0) throw std::invalid_argument("max_depth must be >= 0");
    if (maxPages == 0) throw std::invalid_argument("max_pages must be > 0");
    if (visitedShards == 0) throw std::invalid_argument("visited_shards must be > 0");
    if (bloomFpRate <= 0.0 || bloomFpRate >= 1.0) throw std::invalid_argument("bloom_fp_rate must be in (0,1)");
    if (mockDomains == 0 || mockPages == 0) throw std::invalid_argument("mock pages/domains must be > 0");
    if (mockLatencyMinMs < 0 || mockLatencyMaxMs < mockLatencyMinMs)
        throw std::invalid_argument("invalid mock latency range");
    if (logLevel != "debug" && logLevel != "info" && logLevel != "warn" && logLevel != "error")
        throw std::invalid_argument("invalid log level: " + logLevel);
}

} // namespace dc
