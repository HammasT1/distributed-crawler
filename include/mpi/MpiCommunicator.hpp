#pragma once
#include "concurrency/Frontier.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dc {

class MpiContext;
using Outboxes = std::vector<std::vector<UrlItem>>;

/// Communication statistics of one exchange.
struct ExchangeStats {
    std::uint64_t urlsSent = 0, urlsReceived = 0;
    std::uint64_t bytesSent = 0, bytesReceived = 0;
    std::uint64_t messagesSent = 0;  ///< non-empty batches (one per destination rank)
    double syncMs = 0;               ///< time in MPI_Alltoall (mostly waiting for slower ranks)
    double transferMs = 0;           ///< serialisation + MPI_Alltoallv + deserialisation
};

/// All MPI communication of the crawler, behind a small typed API.
/// Must only be called from the main thread (MPI_THREAD_FUNNELED).
class MpiCommunicator {
public:
    explicit MpiCommunicator(const MpiContext& ctx);

    int rank() const noexcept { return rank_; }
    int size() const noexcept { return size_; }

    // ---------------------------------------------------------------- batching
    /// Wire format of a URL batch (little-endian, homogeneous cluster assumed):
    ///   u32 count, then per item: u32 length, <length> bytes of URL, i32 depth.
    /// Length-prefixing (instead of '\n'-separated text) makes parsing O(n)
    /// and safe for any byte in the URL.
    static std::vector<char> serialize(const std::vector<UrlItem>& items);
    /// Throws std::runtime_error on truncated / corrupt input.
    static std::vector<UrlItem> deserialize(const char* data, std::size_t size);

    /// Personalised all-to-all exchange of URL batches - the heart of the
    /// distributed crawl. Every rank calls it once per round (collective):
    ///   1. MPI_Alltoall   : exchange batch SIZES (one int per rank pair), so
    ///                       every receiver can size its buffer;
    ///   2. MPI_Alltoallv  : exchange the serialised batches themselves.
    /// WHY batching: sending each URL as its own message would pay MPI latency
    /// (~microseconds + a matching envelope) per URL; one batch per destination
    /// per round amortises that over hundreds of URLs.
    /// WHY collective instead of point-to-point Isend/Irecv: no need for
    /// probe/termination logic for in-flight messages - after this call
    /// returns, every URL sent this round has been delivered.
    std::vector<UrlItem> exchange(const Outboxes& outboxes, ExchangeStats& stats);

    // ---------------------------------------------------------------- collectives
    /// Element-wise global sum (MPI_Allreduce) of a small vector.
    std::vector<long long> allreduceSum(const std::vector<long long>& local) const;
    double allreduceMax(double local) const;
    /// Rank `root`'s string is copied to every rank (MPI_Bcast length + bytes).
    void broadcast(std::string& s, int root = 0) const;
    /// MPI_Gather of equal-length double arrays to rank 0 (others get empty).
    std::vector<double> gather(const std::vector<double>& local) const;
    /// MPI_Reduce(SUM) of equal-length double arrays to rank 0.
    std::vector<double> reduceSum(const std::vector<double>& local) const;
    void barrier() const;
    static double wtime();

private:
    int rank_;
    int size_;
};

} // namespace dc
