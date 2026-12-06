# Distributed Web Crawler (C++17 · MPI · OpenMP)

A hybrid-parallel web crawler for the Parallel and Distributed Computing course.
Each **MPI rank** is a crawler node that owns a hash-partition of the web's
domains; inside each rank an **OpenMP thread team** fetches and parses pages
concurrently. Ranks exchange discovered URLs in batches with
`MPI_Alltoall`/`MPI_Alltoallv` in bulk-synchronous rounds and detect global
termination with `MPI_Allreduce`.

See [REPORT.md](REPORT.md) for the design, the synchronization and
communication analysis, and the benchmark results.

---

## 1. Dependencies (Fedora)

All of these are expected to be installed already:

```bash
sudo dnf install gcc-c++ cmake openmpi openmpi-devel libcurl-devel gumbo-parser-devel \
                 json-devel gtest-devel libasan libtsan python3-matplotlib
# optional, only for -DENABLE_UBSAN=ON:
sudo dnf install libubsan
```

OpenMPI is provided as an environment module. Load it in every new shell:

```bash
source /etc/profile.d/modules.sh      # only needed in non-login shells
module load mpi/openmpi-x86_64
```

## 2. Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Targets: `crawler` (main program), `unit_tests` (GoogleTest), `bench_visited`
(visited-set micro-benchmark).

| CMake option | Effect |
|---|---|
| `-DENABLE_ASAN=ON` | AddressSanitizer + LeakSanitizer |
| `-DENABLE_TSAN=ON` | ThreadSanitizer |
| `-DENABLE_UBSAN=ON` | UndefinedBehaviorSanitizer (needs `libubsan`) |
| `-DBUILD_TESTS=OFF` | skip the tests |

The code compiles warning-free with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast ...`.

## 3. Tests

```bash
./build/unit_tests                 # 68 unit tests (URL normalizer, partitioner, sharded set
                                   # concurrency, Bloom filter, extractors, robots.txt,
                                   # MPI batch serialization, frontier, parallel crawl, ...)
scripts/e2e_test.sh build          # end-to-end: generates a site, serves it, crawls it in
                                   # every mode and checks all modes find the same pages
ctest --test-dir build             # both of the above
scripts/sanitize.sh                # ASan + TSan builds: unit tests + real openmp/hybrid crawls
```

The `CurlFetcher` integration tests are skipped unless a test server is
running (`e2e_test.sh` starts one and runs them).

## 4. Running

### 4.1 Start the local test website (always benchmark against this, never real sites)

```bash
python3 tools/gen_site.py --pages 600 --domains 8 --links 8 --out site
python3 tools/serve.py --site site --latency-min 50 --latency-max 200 &
#  -> 8 "domains" on http://127.0.0.1:8001 ... :8008, seed http://127.0.0.1:8001/page0.html
```

`gen_site.py` options: `--pages`, `--domains`, `--links` (random links per
page), `--intra` (probability that a link stays on the same domain), `--skew`
(Zipf exponent for domain sizes, used for the load-imbalance experiment), `--seed`.

### 4.2 The four execution modes

```bash
SEED=http://127.0.0.1:8001/page0.html
# 1. sequential baseline
./build/crawler --mode sequential --seed $SEED --max-depth 100
# 2. OpenMP: 1 process x 8 threads
./build/crawler --mode openmp --threads 8 --seed $SEED --max-depth 100
# 3. MPI: 4 processes x 1 thread
mpirun --oversubscribe -np 4 ./build/crawler --mode mpi --seed $SEED --max-depth 100
# 4. Hybrid: 4 processes x 4 threads
mpirun --oversubscribe -np 4 ./build/crawler --mode hybrid --threads 4 --seed $SEED --max-depth 100
# or from a config file (CLI flags override the file)
mpirun --oversubscribe -np 4 ./build/crawler --config config/local.json --mode hybrid --threads 4
```

Rank 0 prints a per-rank table at the end:

```
=== Crawl summary: mode=hybrid ranks=4 threads/rank=4 ===
rank    pages       ok  errors  robots      sent      recv    busy_s    idle_s    sync_s
   0      153      125       5      13       293       289      1.58      0.20      0.57
...
total: 607 pages (500 ok) in 1.037 s = 585.3 pages/s | 0.29 MB downloaded
comm : 1142 URLs in 27 batches (38.9 KB) over 4 rounds | load imbalance (max/mean) 1.542
```

### 4.3 Output (`--output DIR`, default `output/`)

| File | Content |
|---|---|
| `pages.jsonl` | one JSON object per URL: url, status, depth, bytes, title, outlinks, fetch_ms, content_type, rank, thread, error |
| `edges.csv` | link graph, `source,target` |
| `summary.json` | totals, per-rank metrics, the effective config |
| `rank<R>.log` | per-rank log file |

Per-rank parts are written during the crawl and merged by rank 0 at the end.

### 4.4 Important options

| Option | Meaning |
|---|---|
| `--max-pages N` / `--max-depth N` | global page limit / BFS depth limit |
| `--allow DOMAIN` (repeatable) | restrict the crawl to these domains (and subdomains) |
| `--delay-ms N` | minimum delay between two requests to the same domain |
| `--no-robots` | ignore robots.txt (on by default) |
| `--user-agent STR`, `--timeout-ms N` | HTTP settings |
| `--visited sharded\|bloom`, `--shards N` | visited-set implementation |
| `--extractor gumbo\|regex` | link extractor |
| `--partition domain\|url` | URL-to-rank ownership |
| `--pages-per-round N` | BSP round length per rank (MPI runs) |
| `--fetcher mock` | built-in synthetic web (no network) for quick experiments |
| `--no-results`, `--log-level debug` | output control |

Run `./build/crawler --help` for the full list.

### 4.5 Demo on a small real site (polite)

Pick a small site whose terms allow crawling and keep the crawl tiny. The
crawler fetches and obeys `robots.txt` (including `Crawl-delay`) and waits
`--delay-ms` between requests to the same domain:

```bash
./build/crawler --config config/real_demo.json
# config/real_demo.json: seed https://books.toscrape.com/ (a sandbox site made for
# scraping practice), allowed_domains [books.toscrape.com], max_pages 30,
# politeness_delay_ms 1000
```

## 5. Benchmarks

```bash
scripts/benchmark.sh            # full suite (~50 min on 4 cores): strong + weak scaling, skew,
                                # round length, visited set; writes results/bench.csv
scripts/benchmark.sh quick      # small smoke run
python3 scripts/plot.py         # results/*.png + results/summary.md
```

## 6. Project layout

```
include/{core,net,parse,concurrency,mpi,io}/   headers (one class per file)
src/{core,net,parse,concurrency,mpi,io}/       implementations, src/main.cpp
tests/        GoogleTest unit tests
tools/        gen_site.py, serve.py (synthetic multi-domain website)
scripts/      e2e_test.sh, sanitize.sh, benchmark.sh, plot.py, *.supp
config/       example JSON configs
results/      benchmark CSVs and charts
docs/         README.md, REPORT.md
```
