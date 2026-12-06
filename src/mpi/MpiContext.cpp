#include "mpi/MpiContext.hpp"

#include <cstdlib>
#include <mpi.h>
#include <stdexcept>

namespace dc {

MpiContext::MpiContext(int* argc, char*** argv) {
    if (MPI_Init_thread(argc, argv, MPI_THREAD_FUNNELED, &provided_) != MPI_SUCCESS)
        throw std::runtime_error("MPI_Init_thread failed");
    if (provided_ < MPI_THREAD_FUNNELED) {
        MPI_Finalize();
        throw std::runtime_error("MPI library does not support MPI_THREAD_FUNNELED");
    }
    MPI_Comm_rank(MPI_COMM_WORLD, &rank_);
    MPI_Comm_size(MPI_COMM_WORLD, &size_);
}

MpiContext::~MpiContext() {
    int finalized = 0;
    MPI_Finalized(&finalized);
    if (!finalized) MPI_Finalize();
}

void MpiContext::abort(int code) {
    MPI_Abort(MPI_COMM_WORLD, code);
    std::exit(code); // not reached
}

} // namespace dc
