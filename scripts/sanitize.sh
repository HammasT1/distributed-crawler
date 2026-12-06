#!/usr/bin/env bash
# Build and run the crawler under AddressSanitizer and ThreadSanitizer.
#   - unit tests (incl. concurrent set / frontier / parallel-crawl tests)
#   - real crawls of a generated local site in openmp, mpi and hybrid mode
# Any sanitizer report makes the script fail (exitcode=66).
#
# usage: scripts/sanitize.sh [asan|tsan|all]      (default: all)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WHICH=${1:-all}
PORT=${SAN_PORT:-18201}
if ! command -v mpirun >/dev/null 2>&1; then
    # shellcheck disable=SC1091
    source /etc/profile.d/modules.sh 2>/dev/null && module load mpi/openmpi-x86_64
fi

# OpenMPI's memory "patcher" rewrites mprotect/munmap at run time (for UCX
# registration caches); that collides with the sanitizers' interceptors and
# crashes MPI_Init. It is only a performance feature, so disable it here.
export OMPI_MCA_memory='^patcher'
# PMIx's gds/shmem2 maps a shared segment at a fixed address that TSan's shadow
# memory already occupies; the "hash" data store avoids shared memory.
export PMIX_MCA_gds=hash
# Use OpenMPI's own shared-memory/TCP transports instead of libfabric/UCX:
# fewer uninstrumented progress threads for the sanitizers to trip over.
export OMPI_MCA_pml=ob1 OMPI_MCA_mtl='^ofi' OMPI_MCA_btl='self,sm,tcp'
export LSAN_OPTIONS="suppressions=$ROOT/scripts/lsan.supp:print_suppressions=0"
export ASAN_OPTIONS="detect_leaks=1:exitcode=66:abort_on_error=0"
export TSAN_OPTIONS="suppressions=$ROOT/scripts/tsan.supp:exitcode=66:halt_on_error=0:second_deadlock_stack=1"

WORK="$(mktemp -d -t dc-san-XXXXXX)"
SERVER_PID=""
cleanup() { [[ -n "$SERVER_PID" ]] && kill "$SERVER_PID" 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT

python3 "$ROOT/tools/gen_site.py" --pages 150 --domains 5 --base-port "$PORT" --out "$WORK/site" >/dev/null
python3 "$ROOT/tools/serve.py" --site "$WORK/site" --latency-min 1 --latency-max 4 >/dev/null 2>&1 &
SERVER_PID=$!
for _ in $(seq 50); do curl -sf "http://127.0.0.1:$PORT/robots.txt" >/dev/null 2>&1 && break; sleep 0.1; done
SEED="http://127.0.0.1:$PORT/page0.html"

check_sanitizer() { # kind build-dir
    local kind=$1 dir=$2
    echo "=== $kind: building $dir"
    local flag="-DENABLE_ASAN=ON"; [[ $kind == tsan ]] && flag="-DENABLE_TSAN=ON"
    cmake -S "$ROOT" -B "$dir" -DCMAKE_BUILD_TYPE=RelWithDebInfo $flag >/dev/null
    cmake --build "$dir" -j"$(nproc)" >/dev/null || return 1
    echo "=== $kind: unit tests"
    "$dir/unit_tests" --gtest_brief=1 >"$WORK/$kind-unit.log" 2>&1 || { tail -40 "$WORK/$kind-unit.log"; return 1; }
    echo "    ok"
    local args=(--seed "$SEED" --max-depth 100 --log-level warn --pages-per-round 32)
    echo "=== $kind: openmp crawl (4 threads)"
    "$dir/crawler" --mode openmp --threads 4 "${args[@]}" --output "$WORK/o1" >"$WORK/$kind-omp.log" 2>&1 \
        || { tail -40 "$WORK/$kind-omp.log"; return 1; }
    echo "    ok ($(grep -o 'total: [0-9]* pages' "$WORK/$kind-omp.log"))"
    echo "=== $kind: hybrid crawl (3 ranks x 3 threads, bloom filter)"
    mpirun --oversubscribe -np 3 -x OMPI_MCA_memory -x PMIX_MCA_gds -x OMPI_MCA_pml -x OMPI_MCA_mtl -x OMPI_MCA_btl -x LSAN_OPTIONS -x ASAN_OPTIONS -x TSAN_OPTIONS \
        "$dir/crawler" --mode hybrid --threads 3 --visited bloom "${args[@]}" --output "$WORK/o2" \
        >"$WORK/$kind-hyb.log" 2>&1 || { tail -40 "$WORK/$kind-hyb.log"; return 1; }
    echo "    ok ($(grep -o 'total: [0-9]* pages' "$WORK/$kind-hyb.log"))"
}

# NOTE: plain `if` (not `cond && func`): with set -e, a failure inside a
# function called from an && list would NOT stop the script.
status=0
if [[ $WHICH == asan || $WHICH == all ]]; then check_sanitizer asan "$ROOT/build-asan" || status=1; fi
if [[ $WHICH == tsan || $WHICH == all ]]; then check_sanitizer tsan "$ROOT/build-tsan" || status=1; fi
if (( status == 0 )); then echo "sanitizers: no errors reported"; else echo "sanitizers: FAILED"; fi
exit $status
