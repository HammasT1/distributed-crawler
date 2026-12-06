#pragma once
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace dc {

struct PageRecord {
    std::string url;
    std::string finalUrl;
    long        status = 0;
    int         depth = 0;
    std::size_t bytes = 0;
    std::string title;
    std::size_t outlinks = 0;
    double      fetchMs = 0;
    std::string contentType;
    std::string error;
    int         rank = 0;
    int         thread = 0;
};

/// Writes this rank's results:
///   <dir>/pages_rank<R>.jsonl  - one JSON object per crawled page
///   <dir>/edges_rank<R>.csv    - link graph, "source,target" per line
/// Rank 0 merges all parts into pages.jsonl / edges.csv at the end.
///
/// Thread-safety: records are serialised to a string before taking the
/// mutex; the lock only covers the stream write (ofstream is not thread-safe).
class ResultWriter {
public:
    ResultWriter(const std::string& dir, int rank, bool enabled);

    void writePage(const PageRecord& rec);
    void writeEdges(const std::string& source, const std::vector<std::string>& targets);
    void flush();

    /// Concatenate all per-rank parts into the final files and delete the parts.
    /// Call on rank 0 only, after every rank has flushed (MPI_Barrier).
    static void merge(const std::string& dir, int numRanks);

private:
    bool          enabled_;
    std::mutex    mutex_;
    std::ofstream pages_;
    std::ofstream edges_;
};

} // namespace dc
