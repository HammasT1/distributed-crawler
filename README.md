<div align="center">

<img src="assets/banner.svg" alt="Distributed Web Crawler: hybrid MPI + OpenMP crawler in C++17" width="100%"/>

<br/>

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)
![MPI](https://img.shields.io/badge/MPI-OpenMPI%205-E76624?style=for-the-badge)
![OpenMP](https://img.shields.io/badge/OpenMP-threads-338CED?style=for-the-badge)
![CMake](https://img.shields.io/badge/CMake-3.20+-064F8C?style=for-the-badge&logo=cmake&logoColor=white)
![Fedora](https://img.shields.io/badge/Fedora-Linux-51A2DA?style=for-the-badge&logo=fedora&logoColor=white)

![tests](https://img.shields.io/badge/tests-69%20passing-3FB950?style=flat-square)
![sanitizers](https://img.shields.io/badge/ASan%20%2B%20TSan-clean-E24D8B?style=flat-square)
![warnings](https://img.shields.io/badge/warnings-0%20(--Wall%20--Wextra%20--Wpedantic)-00A888?style=flat-square)
![speedup](https://img.shields.io/badge/speedup-12.1%C3%97-D28E05?style=flat-square)

**A crawler that splits the web across MPI processes and crawls each share with a team of OpenMP threads.**
<br/>
Built for the *Parallel & Distributed Computing* course: measurable speedup, a clean OOP design, and no data races.

[**Quick start**](#quick-start) · [**How it works**](#how-it-works) · [**Results**](#results) · [**Full report**](docs/REPORT.md)

</div>

---

## 🎬 See it run

<div align="center">
<img src="assets/terminal.svg" alt="Terminal: build the project, generate and serve a test site, then crawl it with 4 MPI ranks x 8 threads; 600 pages crawled" width="92%"/>
</div>

> Real output from the commands above. Rank 3 crawled **0 pages** because none of the 8 domains hashed to it.
> That is the load-imbalance effect analysed in the [report](docs/REPORT.md#63-where-the-distributed-overhead-comes-from-imbalance-not-communication).

---

## ✨ Highlights

<table>
<tr>
<td width="50%" valign="top">

### ⚡ Hybrid parallelism
- **MPI ranks** own a hash partition of the web, by domain or by URL
- **OpenMP thread team** per rank, with dynamic work sharing from a shared frontier
- **Bulk-synchronous rounds**: `Alltoall` + `Alltoallv` URL batches, and `Allreduce` for termination
- Same code runs as **sequential · openmp · mpi · hybrid**

</td>
<td width="50%" valign="top">

### 🔒 Correct under concurrency
- Sharded visited set (64 locks, cache-line padded) **or** a lock-free Bloom filter
- Exactly-once crawling: atomic *test-and-set* on the owner rank
- `robots.txt` fetched once per domain using a `shared_future`
- **ThreadSanitizer** and **AddressSanitizer** clean

</td>
</tr>
<tr>
<td valign="top">

### 🤝 Polite by design
- `robots.txt` (RFC 9309), including `Crawl-delay`
- Per-domain rate limiter: reserve a slot under the lock, sleep outside it
- Depth and page limits, allowed domains, custom User-Agent, timeouts
- Handles redirects, 404s, non-HTML content and malformed URLs

</td>
<td valign="top">

### 🧪 Measured, not guessed
- Synthetic multi-domain website with simulated network latency
- Benchmarks for strong and weak scaling, skewed domains, round length and visited-set contention
- Speedup, efficiency, Karp–Flatt, load imbalance and communication volume
- 68 unit tests + an end-to-end test of every mode

</td>
</tr>
</table>

---

<a id="how-it-works"></a>

## ⚙️ How it works

<div align="center">
<img src="assets/pipeline.svg" alt="Each BSP round: MPI_Allreduce termination check, then OpenMP crawl, then MPI_Alltoallv URL exchange, repeated until no URL is pending" width="88%"/>
</div>

```mermaid
flowchart LR
    S([seed URLs]) --> C0
    subgraph R0["🟦 Rank 0 (coordinator)"]
        C0[Frontier] --> T0["OpenMP threads<br/>fetch · parse · route"]
        T0 -- "own domain" --> C0
    end
    subgraph R1["🟧 Rank 1"]
        C1[Frontier] --> T1["OpenMP threads"]
        T1 -- "own domain" --> C1
    end
    T0 -- "other rank's domain<br/>(batched)" --> X{{"MPI_Alltoallv"}}
    T1 -- "batched" --> X
    X --> C0 & C1
    T0 & T1 <-.HTTP.-> W[(🌐 web servers)]
```

1. Each URL has exactly one **owner**: `hash(domain) % P`. Its visited set, `robots.txt` cache and rate limiter all live on that rank.
2. Inside a rank, every thread loops **pop → robots check → rate limit → fetch → parse → route**.
3. Links owned by this rank go straight into the local frontier. Links for another rank go into that thread's private **outbox** (no locks needed).
4. At the end of a round all outboxes are exchanged in one collective, and owners deduplicate what they receive.
5. `MPI_Allreduce(pending)` returns 0 on every rank at the same time, so all ranks stop together.

The class diagram, the synchronisation table and the communication analysis are in [**docs/REPORT.md**](docs/REPORT.md).

---

<a id="quick-start"></a>

## 🚀 Quick start

### 0️⃣ Prerequisites (Fedora)

```bash
sudo dnf install gcc-c++ cmake openmpi openmpi-devel libcurl-devel gumbo-parser-devel \
                 json-devel gtest-devel libasan libtsan python3-matplotlib
```

### 1️⃣ Clone

```bash
git clone https://github.com/HammasT1/distributed-crawler.git
cd distributed-crawler
```

### 2️⃣ Load MPI (needed in every new terminal)

```bash
source /etc/profile.d/modules.sh      # only if `module` is not found
module load mpi/openmpi-x86_64
mpirun --version                      # should print Open MPI 5.x
```

### 3️⃣ Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

This produces `build/crawler`, `build/unit_tests` and `build/bench_visited`.

### 4️⃣ Run the tests

```bash
ctest --test-dir build --output-on-failure    # 68 unit tests + end-to-end test of all modes
```

### 5️⃣ Start the local test website

> [!IMPORTANT]
> Benchmarks and experiments run against this **local** synthetic site, never against real websites.

```bash
python3 tools/gen_site.py --pages 600 --domains 8 --out site      # 8 fake domains
python3 tools/serve.py --site site --latency-min 50 --latency-max 200 &
# -> serving on http://127.0.0.1:8001 ... :8008 with 50-200 ms simulated latency
```

### 6️⃣ Crawl in any of the four modes

```bash
SEED=http://127.0.0.1:8001/page0.html
```

| Mode | Command |
|---|---|
| 🐢 **Sequential** (baseline) | `./build/crawler --mode sequential --seed $SEED --max-depth 100` |
| 🧵 **OpenMP**, 1 process × 8 threads | `./build/crawler --mode openmp --threads 8 --seed $SEED --max-depth 100` |
| 🖧 **MPI**, 4 processes × 1 thread | `mpirun -np 4 ./build/crawler --mode mpi --seed $SEED --max-depth 100` |
| 🚀 **Hybrid**, 4 processes × 8 threads | `mpirun -np 4 ./build/crawler --mode hybrid --threads 8 --seed $SEED --max-depth 100` |

> [!TIP]
> Add `--oversubscribe` to `mpirun` if you ask for more ranks than you have CPU cores.

### 7️⃣ Inspect the results

```bash
ls output/                          # pages.jsonl  edges.csv  summary.json  rank*.log
head -3 output/pages.jsonl          # one JSON record per page (url, status, depth, title, ...)
python3 -m json.tool output/summary.json | head -30
```

### 8️⃣ Stop the test server

```bash
kill %1          # or: pkill -f tools/serve.py
```

<details>
<summary><b>🧪 More: no-network mode, config files, a real site</b></summary>

<br/>

**Built-in mock web** (no server needed, deterministic):

```bash
./build/crawler --config config/mock.json
```

**From a JSON config** (CLI flags override the file):

```bash
mpirun -np 4 ./build/crawler --config config/local.json --threads 4
```

**Small, polite crawl of a real site** (a sandbox made for scraping practice; obeys robots.txt and waits 1 s between requests):

```bash
./build/crawler --config config/real_demo.json
```

</details>

<details>
<summary><b>📈 More: run the benchmarks and draw the charts</b></summary>

<br/>

```bash
scripts/benchmark.sh quick     # ~2 min smoke run
scripts/benchmark.sh           # full suite, about 50 min on 4 cores -> results/bench.csv
python3 scripts/plot.py        # -> results/*.png + results/summary.md
```

</details>

<details>
<summary><b>🛡️ More: sanitizer builds (ASan / TSan)</b></summary>

<br/>

```bash
scripts/sanitize.sh            # builds both, runs unit tests + real OpenMP and MPI crawls
scripts/sanitize.sh tsan       # just ThreadSanitizer
```

For UndefinedBehaviorSanitizer: `sudo dnf install libubsan`, then `cmake -B build-ubsan -DENABLE_UBSAN=ON`.

</details>

<details>
<summary><b>🎛️ All command-line options</b></summary>

<br/>

| Option | Meaning |
|---|---|
| `--mode sequential\|openmp\|mpi\|hybrid` | execution mode |
| `--threads N` | OpenMP threads per rank |
| `--seed URL` *(repeatable)* | start URL(s) |
| `--max-pages N` · `--max-depth N` | global page limit · BFS depth limit |
| `--allow DOMAIN` *(repeatable)* | only crawl these domains (and subdomains) |
| `--delay-ms N` | politeness delay per domain |
| `--no-robots` | ignore robots.txt |
| `--user-agent STR` · `--timeout-ms N` | HTTP settings |
| `--visited sharded\|bloom` · `--shards N` | visited-set implementation |
| `--extractor gumbo\|regex` | link extractor |
| `--partition domain\|url` | URL → rank ownership |
| `--pages-per-round N` | BSP round length (pages per rank) |
| `--fetcher curl\|mock` | real HTTP or built-in mock web |
| `--output DIR` · `--no-results` · `--log-level LEVEL` | output control |
| `--config FILE` | load settings from JSON |

</details>

---

<a id="results"></a>

## 📊 Results

*600-page synthetic site, 50–150 ms latency per request, mean of 3 runs, 4-core laptop.*

<div align="center">
<img src="results/speedup.png" alt="Strong-scaling speedup: OpenMP reaches 7.8x on 8 threads, hybrid 4 ranks x 8 threads reaches 12.1x" width="49%"/>
<img src="results/throughput.png" alt="Throughput by configuration: from 9 pages/s sequential to 110 pages/s for hybrid 4x8" width="49%"/>
</div>

| Configuration | Time | Speedup | Efficiency |
|---|---:|---:|---:|
| Sequential | 73.6 s | 1.0× | 100% |
| OpenMP 1 × 8 | 9.5 s | **7.8×** | 97% |
| MPI 4 × 1 | 45.3 s | 1.6× | 41% |
| Hybrid 2 × 8 | 7.1 s | 10.3× | 65% |
| Hybrid 4 × 8 | 6.1 s | **12.1×** | 38% |

<div align="center">
<img src="results/load_balance.png" alt="Pages per rank: domain partitioning is unbalanced, URL partitioning is balanced" width="49%"/>
<img src="results/visited_set.png" alt="Visited-set throughput: a global lock slows down with more threads, sharding scales, the Bloom filter is fastest" width="49%"/>
</div>

- **Threads scale almost linearly.** The work is network-bound, so 8 threads overlap 8 waits even on 4 cores.
- **MPI is limited by load imbalance, not communication.** A whole crawl sends only ~36 KB, but one rank owned half the domains.
- **URL partitioning** balances the skewed site (imbalance 1.06) and runs **30% faster**, but sends twice as many messages and weakens per-domain politeness.
- **One global lock gets slower** as threads are added. 64 shards scale; the Bloom filter is fastest and uses **59× less memory**.

📄 Full analysis (Amdahl, Gustafson, Karp–Flatt, BSP round length): [**docs/REPORT.md**](docs/REPORT.md)

---

## 🗂️ Project structure

```text
distributed-crawler/
├── include/            headers, one class per file
│   ├── core/           Config, Url, UrlNormalizer, CrawlerNode, Coordinator, Metrics, ...
│   ├── net/            IFetcher → CurlFetcher / MockFetcher, RobotsCache, DomainRateLimiter
│   ├── parse/          ILinkExtractor → Gumbo / Regex, RobotsRules
│   ├── concurrency/    Frontier, IVisitedSet → ShardedHashSet / BloomFilter
│   ├── mpi/            MpiContext, MpiCommunicator, Partitioner
│   └── io/             Logger, ResultWriter
├── src/                implementations + main.cpp + bench_visited.cpp
├── tests/              GoogleTest unit tests
├── tools/              gen_site.py · serve.py (synthetic multi-domain website)
├── scripts/            benchmark.sh · plot.py · e2e_test.sh · sanitize.sh
├── config/             example JSON configs
├── results/            benchmark CSV + charts
├── assets/             README animations (scripts/make_readme_assets.py)
└── docs/               REPORT.md · detailed README
```

---

<div align="center">

**Built with** C++17 · OpenMPI · OpenMP · libcurl · gumbo-parser · nlohmann/json · GoogleTest · matplotlib

<sub>Parallel & Distributed Computing, semester project</sub>

</div>
