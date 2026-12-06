#include "io/ResultWriter.hpp"

#include <filesystem>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace dc {
namespace {
std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + '"';
}
} // namespace

ResultWriter::ResultWriter(const std::string& dir, int rank, bool enabled) : enabled_(enabled) {
    if (!enabled_) return;
    std::filesystem::create_directories(dir);
    const std::string r = std::to_string(rank);
    pages_.open(dir + "/pages_rank" + r + ".jsonl", std::ios::trunc);
    edges_.open(dir + "/edges_rank" + r + ".csv", std::ios::trunc);
    if (!pages_ || !edges_) throw std::runtime_error("cannot open result files in " + dir);
}

void ResultWriter::writePage(const PageRecord& rec) {
    if (!enabled_) return;
    nlohmann::json j = {
        {"url", rec.url}, {"status", rec.status}, {"depth", rec.depth}, {"bytes", rec.bytes},
        {"title", rec.title}, {"outlinks", rec.outlinks}, {"fetch_ms", rec.fetchMs},
        {"content_type", rec.contentType}, {"rank", rec.rank}, {"thread", rec.thread}};
    if (rec.finalUrl != rec.url) j["final_url"] = rec.finalUrl;
    if (!rec.error.empty()) j["error"] = rec.error;
    // Invalid UTF-8 in titles must not throw: replace bad bytes.
    const std::string line = j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + '\n';
    std::lock_guard<std::mutex> lock(mutex_);
    pages_ << line;
}

void ResultWriter::writeEdges(const std::string& source, const std::vector<std::string>& targets) {
    if (!enabled_ || targets.empty()) return;
    std::string block;
    const std::string src = csvField(source);
    for (const auto& t : targets) block += src + ',' + csvField(t) + '\n';
    std::lock_guard<std::mutex> lock(mutex_);
    edges_ << block;
}

void ResultWriter::flush() {
    if (!enabled_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    pages_.flush();
    edges_.flush();
}

void ResultWriter::merge(const std::string& dir, int numRanks) {
    namespace fs = std::filesystem;
    std::ofstream pages(dir + "/pages.jsonl", std::ios::trunc);
    std::ofstream edges(dir + "/edges.csv", std::ios::trunc);
    edges << "source,target\n";
    for (int r = 0; r < numRanks; ++r) {
        const std::string pp = dir + "/pages_rank" + std::to_string(r) + ".jsonl";
        const std::string ep = dir + "/edges_rank" + std::to_string(r) + ".csv";
        if (std::ifstream in(pp); in) pages << in.rdbuf();
        if (std::ifstream in(ep); in) edges << in.rdbuf();
        std::error_code ec;
        fs::remove(pp, ec);
        fs::remove(ep, ec);
    }
}

} // namespace dc
