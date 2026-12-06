#pragma once

namespace dc {

/// RAII wrapper around MPI_Init_thread / MPI_Finalize.
///
/// Thread level: we request MPI_THREAD_FUNNELED - the process may be
/// multi-threaded (OpenMP), but ONLY the main thread makes MPI calls. That is
/// exactly our design: all communication happens between rounds, outside the
/// OpenMP parallel region. FUNNELED is cheaper than MPI_THREAD_MULTIPLE
/// (no internal locking inside the MPI library) and universally supported.
class MpiContext {
public:
    MpiContext(int* argc, char*** argv);
    ~MpiContext();
    MpiContext(const MpiContext&) = delete;
    MpiContext& operator=(const MpiContext&) = delete;

    int  rank() const noexcept { return rank_; }
    int  size() const noexcept { return size_; }
    bool isRoot() const noexcept { return rank_ == 0; }
    int  threadLevel() const noexcept { return provided_; }

    /// Kill all ranks (use when one rank hits an unrecoverable error;
    /// otherwise the others would block forever in the next collective).
    [[noreturn]] static void abort(int code);

private:
    int rank_ = 0;
    int size_ = 1;
    int provided_ = 0;
};

} // namespace dc
