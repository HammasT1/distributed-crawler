#!/usr/bin/env bash
# Benchmark suite for the distributed crawler. Results -> results/bench.csv
#
# Experiments (each configuration repeated $REPS times):
#   strong  : fixed synthetic site, every mode with threads in {1,2,4,8} and
#             ranks in {1,2,4}  -> speedup, efficiency, throughput (Amdahl)
#   weak    : work grows with the number of workers (max_pages = PER_WORKER*w)
#             -> scaled speedup (Gustafson)
#   skew    : Zipf-skewed domain sizes, domain vs URL partitioning
#             -> load imbalance vs communication volume
#   round   : hybrid 4x4 with different pages-per-round -> BSP sync overhead
#   visited : sharded hash set vs Bloom filter inside a real crawl
# plus the visited-set micro-benchmark (bench_visited) -> results/visited_bench.csv
#
# Everything runs against tools/serve.py on localhost (never real websites).
#
# usage: scripts/benchmark.sh [quick]
#   env: PAGES (600) LAT_MIN (50) LAT_MAX (150) REPS (3) EXPERIMENTS ("strong weak skew round visited")
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build"
RESULTS="$ROOT/results"
CRAWLER="$BUILD/crawler"

PAGES=${PAGES:-600}
LAT_MIN=${LAT_MIN:-50}
LAT_MAX=${LAT_MAX:-150}
REPS=${REPS:-3}
PER_WORKER=${PER_WORKER:-60}
EXPERIMENTS=${EXPERIMENTS:-"strong weak skew round visited"}
if [[ "${1:-}" == quick ]]; then PAGES=200; LAT_MIN=10; LAT_MAX=30; REPS=1; PER_WORKER=25; fi

if ! command -v mpirun >/dev/null 2>&1; then
    # shellcheck disable=SC1091
    source /etc/profile.d/modules.sh 2>/dev/null && module load mpi/openmpi-x86_64
fi
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j"$(nproc)" >/dev/null

mkdir -p "$RESULTS"
WORK="$(mktemp -d -t dc-bench-XXXXXX)"
SERVER_PID=""
stop_server() { [[ -n "$SERVER_PID" ]] && kill "$SERVER_PID" 2>/dev/null && wait "$SERVER_PID" 2>/dev/null || true; SERVER_PID=""; }
cleanup() { stop_server; rm -rf "$WORK"; }
trap cleanup EXIT

CSV="$RESULTS/bench.csv"
echo "experiment,mode,ranks,threads,workers,rep,pages,pages_ok,elapsed_s,pages_per_sec,urls_sent,bytes_sent,messages,rounds,load_imbalance,idle_frac,sync_wait_ms_max,comm_ms_total,visited,partition,pages_per_round,visited_bytes,max_pages,per_rank_pages" >"$CSV"

# start_site NAME PORT gen_site-args...
start_site() {
    local name=$1 port=$2; shift 2
    stop_server
    python3 "$ROOT/tools/gen_site.py" --base-port "$port" --out "$WORK/$name" "$@"
    python3 "$ROOT/tools/serve.py" --site "$WORK/$name" --latency-min "$LAT_MIN" --latency-max "$LAT_MAX" \
        >"$WORK/$name.serve.log" 2>&1 &
    SERVER_PID=$!
    for _ in $(seq 100); do curl -sf "http://127.0.0.1:$port/robots.txt" >/dev/null 2>&1 && break; sleep 0.1; done
    SEED="http://127.0.0.1:$port/page0.html"
}

# run EXPERIMENT MODE RANKS THREADS REP [extra crawler args...]
run() {
    local exp=$1 mode=$2 p=$3 t=$4 rep=$5; shift 5
    local out="$WORK/out"
    rm -rf "$out"
    local cmd=("$CRAWLER")
    [[ $mode == mpi || $mode == hybrid ]] && cmd=(mpirun --oversubscribe --bind-to none -np "$p" "$CRAWLER")
    "${cmd[@]}" --mode "$mode" --threads "$t" --seed "$SEED" --max-depth 1000 --log-level warn \
        --delay-ms 0 --output "$out" "$@" >"$WORK/last.log" 2>&1 || { cat "$WORK/last.log"; exit 1; }
    python3 - "$out/summary.json" "$exp" "$rep" >>"$CSV" <<'PY'
import json, sys
s = json.load(open(sys.argv[1])); c = s["config"]
per_rank = ";".join(str(int(r["pages"])) for r in s["per_rank"])
row = [sys.argv[2], s["mode"], s["ranks"], s["threads"], int(s["workers"]), sys.argv[3],
       int(s["pages"]), int(s["pages_ok"]), f'{s["elapsed_s"]:.4f}', f'{s["pages_per_sec"]:.3f}',
       int(s["urls_sent"]), int(s["bytes_sent"]), int(s["messages_sent"]), int(s["rounds"]),
       f'{s["load_imbalance"]:.4f}', f'{s["thread_idle_frac"]:.4f}', f'{s["sync_wait_ms_max"]:.1f}',
       f'{s["comm_ms_total"]:.2f}', s["visited"], s["partition"], s["pages_per_round"],
       int(s["visited_bytes"]), c["max_pages"], per_rank]
print(",".join(map(str, row)))
PY
    printf "  %-8s %-10s P=%d T=%d rep=%d  %s\n" "$exp" "$mode" "$p" "$t" "$rep" \
        "$(tail -1 "$CSV" | awk -F, '{printf "%5d pages  %7.2f s  %7.1f pages/s  imbalance %.2f", $7, $9, $10, $15}')"
}

# Strong-scaling configurations: mode:ranks:threads
STRONG=(sequential:1:1 openmp:1:2 openmp:1:4 openmp:1:8 mpi:2:1 mpi:4:1
        hybrid:2:2 hybrid:2:4 hybrid:2:8 hybrid:4:2 hybrid:4:4 hybrid:4:8)
START=$(date +%s)
echo "benchmark: pages=$PAGES latency=${LAT_MIN}-${LAT_MAX}ms reps=$REPS  ($(nproc) cores)"

for exp in $EXPERIMENTS; do
case $exp in
strong)
    echo "== strong scaling"
    start_site strong 19001 --pages "$PAGES" --domains 8 --links 8 --seed 1
    for rep in $(seq "$REPS"); do
        for cfg in "${STRONG[@]}"; do
            IFS=: read -r m p t <<<"$cfg"
            run strong "$m" "$p" "$t" "$rep" --max-pages 100000
        done
    done ;;
weak)
    echo "== weak scaling (max_pages = $PER_WORKER x workers)"
    start_site weak 19101 --pages $((PER_WORKER * 16 * 2)) --domains 16 --links 8 --seed 2
    for rep in $(seq "$REPS"); do
        for cfg in sequential:1:1 openmp:1:2 hybrid:2:2 hybrid:2:4 hybrid:4:4; do
            IFS=: read -r m p t <<<"$cfg"
            run weak "$m" "$p" "$t" "$rep" --max-pages $((PER_WORKER * p * t))
        done
    done ;;
skew)
    echo "== skewed domains: domain vs url partitioning"
    start_site skew 19201 --pages "$PAGES" --domains 12 --links 8 --skew 1.2 --seed 3
    for rep in $(seq "$REPS"); do
        for part in domain url; do
            run skew hybrid 4 4 "$rep" --max-pages 100000 --partition "$part"
        done
    done ;;
round)
    echo "== BSP round length (pages-per-round)"
    start_site round 19301 --pages "$PAGES" --domains 8 --links 8 --seed 1
    for rep in $(seq "$REPS"); do
        for ppr in 8 32 128 512; do
            run round hybrid 4 4 "$rep" --max-pages 100000 --pages-per-round "$ppr"
        done
    done ;;
visited)
    echo "== visited set inside a crawl"
    start_site visited 19401 --pages "$PAGES" --domains 8 --links 8 --seed 1
    for rep in $(seq "$REPS"); do
        for v in sharded bloom; do
            run visited hybrid 2 4 "$rep" --max-pages 100000 --visited "$v"
        done
    done
    echo "== visited-set micro-benchmark"
    "$BUILD/bench_visited" 500000 "$RESULTS/visited_bench.csv" ;;
esac
done
stop_server
echo "done in $(( $(date +%s) - START )) s -> $CSV"
echo "plot with: python3 scripts/plot.py"
