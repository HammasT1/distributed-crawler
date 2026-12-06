#!/usr/bin/env bash
# End-to-end test: generate a small site, serve it, crawl it in every mode and
# check that every configuration discovers exactly the same set of pages.
#
# usage: scripts/e2e_test.sh [build-dir]        (default: build)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$(cd "${1:-$ROOT/build}" && pwd)"
CRAWLER="$BUILD/crawler"
PORT=${E2E_PORT:-18001}
PAGES=${E2E_PAGES:-240}
NP=${E2E_NP:-4}

if ! command -v mpirun >/dev/null 2>&1; then
    # shellcheck disable=SC1091
    source /etc/profile.d/modules.sh 2>/dev/null && module load mpi/openmpi-x86_64
fi

WORK="$(mktemp -d -t dc-e2e-XXXXXX)"
SERVER_PID=""
cleanup() {
    [[ -n "$SERVER_PID" ]] && kill "$SERVER_PID" 2>/dev/null || true
    rm -rf "$WORK"
}
trap cleanup EXIT

python3 "$ROOT/tools/gen_site.py" --pages "$PAGES" --domains 6 --links 6 \
    --base-port "$PORT" --out "$WORK/site" >/dev/null
python3 "$ROOT/tools/serve.py" --site "$WORK/site" --latency-min 1 --latency-max 5 \
    --slow-seconds 5 >"$WORK/serve.log" 2>&1 &
SERVER_PID=$!
for _ in $(seq 50); do
    curl -sf "http://127.0.0.1:$PORT/robots.txt" >/dev/null 2>&1 && break
    sleep 0.1
done

SEED="http://127.0.0.1:$PORT/page0.html"
COMMON=(--seed "$SEED" --max-depth 100 --max-pages 100000 --log-level warn --pages-per-round 64)
fail=0

check() { # name expected_pages_ok summary.json
    local got
    got=$(python3 -c "import json,sys; print(int(json.load(open(sys.argv[1]))['pages_ok']))" "$3")
    if [[ "$got" == "$2" ]]; then
        printf "  %-34s OK   (pages_ok=%s)\n" "$1" "$got"
    else
        printf "  %-34s FAIL (pages_ok=%s, expected %s)\n" "$1" "$got" "$2"
        fail=1
    fi
}

run() { # name, then crawler args (may start with mpirun)
    local name=$1; shift
    local out="$WORK/out-$name"
    if ! "$@" "${COMMON[@]}" --output "$out" >"$WORK/$name.log" 2>&1; then
        echo "  $name: crawler exited with error"; tail -20 "$WORK/$name.log"; fail=1; return
    fi
    check "$name" "$PAGES" "$out/summary.json"
}

MPI=(mpirun --oversubscribe -np "$NP")
echo "e2e: $PAGES pages on 6 domains, server on :$PORT"
run sequential            "$CRAWLER" --mode sequential
run openmp-4              "$CRAWLER" --mode openmp --threads 4
run mpi-$NP               "${MPI[@]}" "$CRAWLER" --mode mpi
run hybrid-${NP}x3        "${MPI[@]}" "$CRAWLER" --mode hybrid --threads 3
run hybrid-bloom          "${MPI[@]}" "$CRAWLER" --mode hybrid --threads 2 --visited bloom
run hybrid-regex          "${MPI[@]}" "$CRAWLER" --mode hybrid --threads 2 --extractor regex
run hybrid-url-partition  "${MPI[@]}" "$CRAWLER" --mode hybrid --threads 2 --partition url
run mpi-2-no-dedup        mpirun --oversubscribe -np 2 "$CRAWLER" --mode mpi --no-dedup-outgoing

# page limit is respected (may overshoot by < ranks)
"${MPI[@]}" "$CRAWLER" --mode hybrid --threads 2 --seed "$SEED" --max-pages 50 --log-level warn \
    --output "$WORK/out-limit" >/dev/null 2>&1
lim=$(python3 -c "import json; print(int(json.load(open('$WORK/out-limit/summary.json'))['pages']))")
if (( lim >= 50 && lim < 50 + NP )); then echo "  max-pages=50                       OK   (pages=$lim)"
else echo "  max-pages=50                       FAIL (pages=$lim)"; fail=1; fi

# the merged link graph must be identical regardless of mode
a=$(sort "$WORK/out-sequential/edges.csv" | md5sum | cut -d' ' -f1)
b=$(sort "$WORK/out-hybrid-${NP}x3/edges.csv" | md5sum | cut -d' ' -f1)
if [[ "$a" == "$b" ]]; then echo "  edge list sequential == hybrid     OK"
else echo "  edge list sequential == hybrid     FAIL"; fail=1; fi

# CurlFetcher integration tests against the live server
if DC_TEST_SERVER="http://127.0.0.1:$PORT" "$BUILD/unit_tests" --gtest_filter='CurlFetcher*' \
        >"$WORK/curl.log" 2>&1; then
    echo "  CurlFetcher integration tests      OK"
else
    echo "  CurlFetcher integration tests      FAIL"; tail -30 "$WORK/curl.log"; fail=1
fi

exit $fail
