#include "mpi/MpiCommunicator.hpp"

#include "mpi/MpiContext.hpp"

#include <climits>
#include <cstring>
#include <mpi.h>
#include <stdexcept>

namespace dc {
namespace {

template <typename T>
void put(std::vector<char>& buf, T v) {
    const auto off = buf.size();
    buf.resize(off + sizeof(T));
    std::memcpy(buf.data() + off, &v, sizeof(T)); // memcpy: no alignment assumptions
}

template <typename T>
T get(const char* data, std::size_t size, std::size_t& pos) {
    if (size - pos < sizeof(T)) throw std::runtime_error("URL batch truncated");
    T v;
    std::memcpy(&v, data + pos, sizeof(T));
    pos += sizeof(T);
    return v;
}

int toInt(std::size_t n) {
    if (n > static_cast<std::size_t>(INT_MAX))
        throw std::overflow_error("MPI message exceeds INT_MAX bytes; lower pages_per_round");
    return static_cast<int>(n);
}

} // namespace

MpiCommunicator::MpiCommunicator(const MpiContext& ctx) : rank_(ctx.rank()), size_(ctx.size()) {}

std::vector<char> MpiCommunicator::serialize(const std::vector<UrlItem>& items) {
    std::vector<char> buf;
    if (items.empty()) return buf; // empty batch = zero bytes on the wire
    std::size_t total = sizeof(std::uint32_t);
    for (const auto& it : items) total += 2 * sizeof(std::uint32_t) + it.url.size();
    buf.reserve(total);
    put<std::uint32_t>(buf, static_cast<std::uint32_t>(items.size()));
    for (const auto& it : items) {
        put<std::uint32_t>(buf, static_cast<std::uint32_t>(it.url.size()));
        buf.insert(buf.end(), it.url.begin(), it.url.end());
        put<std::int32_t>(buf, static_cast<std::int32_t>(it.depth));
    }
    return buf;
}

std::vector<UrlItem> MpiCommunicator::deserialize(const char* data, std::size_t size) {
    std::vector<UrlItem> items;
    if (size == 0) return items;
    std::size_t pos = 0;
    const auto count = get<std::uint32_t>(data, size, pos);
    // Each item needs >= 8 bytes: reject absurd counts before reserving memory.
    if (count > size / 8) throw std::runtime_error("URL batch: invalid item count");
    items.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto len = get<std::uint32_t>(data, size, pos);
        if (size - pos < len) throw std::runtime_error("URL batch truncated (url)");
        UrlItem item;
        item.url.assign(data + pos, len);
        pos += len;
        item.depth = get<std::int32_t>(data, size, pos);
        items.push_back(std::move(item));
    }
    if (pos != size) throw std::runtime_error("URL batch has trailing bytes");
    return items;
}

std::vector<UrlItem> MpiCommunicator::exchange(const Outboxes& outboxes, ExchangeStats& stats) {
    if (static_cast<int>(outboxes.size()) != size_)
        throw std::invalid_argument("exchange: need one outbox per rank");
    const auto usz = static_cast<std::size_t>(size_);

    double t0 = MPI_Wtime();
    // --- serialise every destination's batch into one contiguous send buffer
    std::vector<int> sendCounts(usz), sendDispls(usz);
    std::vector<char> sendBuf;
    for (std::size_t r = 0; r < usz; ++r) {
        const std::vector<char> part = serialize(outboxes[r]);
        sendDispls[r] = toInt(sendBuf.size());
        sendCounts[r] = toInt(part.size());
        sendBuf.insert(sendBuf.end(), part.begin(), part.end());
        if (!outboxes[r].empty() && static_cast<int>(r) != rank_) {
            stats.urlsSent += outboxes[r].size();
            stats.bytesSent += part.size();
            ++stats.messagesSent;
        }
    }
    double t1 = MPI_Wtime();

    // --- step 1: everybody learns how many bytes it will receive from everybody
    std::vector<int> recvCounts(usz), recvDispls(usz);
    MPI_Alltoall(sendCounts.data(), 1, MPI_INT, recvCounts.data(), 1, MPI_INT, MPI_COMM_WORLD);
    double t2 = MPI_Wtime();

    std::size_t total = 0;
    for (std::size_t r = 0; r < usz; ++r) {
        recvDispls[r] = toInt(total);
        total += static_cast<std::size_t>(recvCounts[r]);
    }
    toInt(total);
    std::vector<char> recvBuf(total);

    // --- step 2: the actual personalised exchange of batches
    // (data() of an empty vector may be null; MPI accepts that with count 0)
    MPI_Alltoallv(sendBuf.data(), sendCounts.data(), sendDispls.data(), MPI_BYTE,
                  recvBuf.data(), recvCounts.data(), recvDispls.data(), MPI_BYTE, MPI_COMM_WORLD);

    std::vector<UrlItem> received;
    for (std::size_t r = 0; r < usz; ++r) {
        auto part = deserialize(recvBuf.data() + recvDispls[r], static_cast<std::size_t>(recvCounts[r]));
        if (static_cast<int>(r) != rank_) {
            stats.urlsReceived += part.size();
            stats.bytesReceived += static_cast<std::size_t>(recvCounts[r]);
        }
        for (auto& item : part) received.push_back(std::move(item));
    }
    const double t3 = MPI_Wtime();
    stats.syncMs += (t2 - t1) * 1000.0;
    stats.transferMs += ((t1 - t0) + (t3 - t2)) * 1000.0;
    return received;
}

std::vector<long long> MpiCommunicator::allreduceSum(const std::vector<long long>& local) const {
    std::vector<long long> global(local.size());
    MPI_Allreduce(local.data(), global.data(), toInt(local.size()), MPI_LONG_LONG, MPI_SUM,
                  MPI_COMM_WORLD);
    return global;
}

double MpiCommunicator::allreduceMax(double local) const {
    double global = 0;
    MPI_Allreduce(&local, &global, 1, MPI_DOUBLE, MPI_MAX, MPI_COMM_WORLD);
    return global;
}

void MpiCommunicator::broadcast(std::string& s, int root) const {
    unsigned long long len = s.size();
    MPI_Bcast(&len, 1, MPI_UNSIGNED_LONG_LONG, root, MPI_COMM_WORLD);
    s.resize(static_cast<std::size_t>(len));
    MPI_Bcast(s.data(), toInt(s.size()), MPI_CHAR, root, MPI_COMM_WORLD);
}

std::vector<double> MpiCommunicator::gather(const std::vector<double>& local) const {
    std::vector<double> all(rank_ == 0 ? local.size() * static_cast<std::size_t>(size_) : 0);
    MPI_Gather(local.data(), toInt(local.size()), MPI_DOUBLE, all.data(), toInt(local.size()),
               MPI_DOUBLE, 0, MPI_COMM_WORLD);
    return all;
}

std::vector<double> MpiCommunicator::reduceSum(const std::vector<double>& local) const {
    std::vector<double> out(rank_ == 0 ? local.size() : 0);
    MPI_Reduce(local.data(), out.data(), toInt(local.size()), MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    return out;
}

void MpiCommunicator::barrier() const { MPI_Barrier(MPI_COMM_WORLD); }
double MpiCommunicator::wtime() { return MPI_Wtime(); }

} // namespace dc
