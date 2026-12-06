# Distributed Web Crawler: Project Report

*Parallel and Distributed Computing, semester project.*
*C++17 · MPI (OpenMPI 5) · OpenMP · libcurl · gumbo-parser*

---

## 1. Problem statement

A web crawler starts from seed URLs, downloads each page, extracts its links and
repeats for every new link until a limit is reached. Done naively on one thread
it spends almost all its time **waiting for the network**: on our test site a page
takes 50–150 ms to arrive but only about 0.3 ms to parse. The work is large, irregular
and graph-shaped, which makes it a good target for parallel and distributed processing:

* **Parallelism inside one machine.** Many outstanding requests overlap their
  latencies. This is I/O parallelism, so it pays off even with more threads than cores.
* **Distribution across machines.** The URL space is split between processes,
  each with its own memory, network link and politeness state.

The hard parts are the coordination problems:

1. **Deduplication.** Every URL must be crawled exactly once, although thousands of
   pages link to it and many threads and processes discover it at the same time.
2. **Politeness.** Respect `robots.txt` and do not hammer any single server.
3. **Termination.** Decide when the crawl is globally finished, even though new
   work is still being generated on other processes.
4. **Load balance.** Real websites differ enormously in size.

Goal: implement sequential, OpenMP, MPI and hybrid MPI+OpenMP versions in one
code base, and measure speedup, efficiency, communication volume, idle time and
load imbalance.

---

## 2. Architecture

### 2.1 Overview

```mermaid
flowchart LR
    subgraph R0["MPI rank 0 (coordinator + crawler node)"]
        C0[Coordinator<br/>config Bcast, seeds,<br/>Gather/Reduce stats,<br/>merge results]
        subgraph T0["OpenMP team"]
            t00[thread 0]
            t01[thread 1]
            t0n[thread N-1]
        end
        F0[(Frontier<br/>BFS queue)]
        V0[(Visited set)]
    end
    subgraph R1["MPI rank 1"]
        subgraph T1["OpenMP team"]
            t10[thread 0]
            t1n[thread N-1]
        end
        F1[(Frontier)]
        V1[(Visited set)]
    end
    subgraph RP["MPI rank P-1"]
        FP[(Frontier)]
        VP[(Visited set)]
    end
    WEB[(Web servers<br/>domain d owned by rank<br/>hash d mod P)]
    T0 <-->|HTTP| WEB
    T1 <-->|HTTP| WEB
    R0 <-->|"MPI_Alltoallv<br/>URL batches"| R1
    R1 <-->|"MPI_Alltoallv"| RP
    R0 <-->|"MPI_Alltoallv"| RP
```

* **Ownership.** `owner(url) = FNV1a(domain(url)) mod P`. Every domain belongs to
  exactly one rank, which keeps that domain's frontier entries, visited-set entries,
  `robots.txt` cache and rate limiter. *Domain* means `host[:port]`, so the 8 fake
  sites on `127.0.0.1:8001…8008` are 8 domains.
* **Inside a rank** an OpenMP team runs `pop → robots check → rate limit → fetch → parse → route`
  on a shared frontier.
* **Routing** of each discovered link:
  * owned by this rank: `visited.insert()` (test-and-set), then push it to the local frontier;
  * owned by another rank: append it to this thread's private outbox for that rank.
* **Between rounds** the ranks exchange the outboxes with one collective
  (`MPI_Alltoall` for sizes, then `MPI_Alltoallv` for data). Each owner dedups against
  its own visited set, and an `MPI_Allreduce` decides whether to continue.

### 2.2 Round structure (Bulk-Synchronous Parallel)

```mermaid
sequenceDiagram
    participant R0 as Rank 0
    participant R1 as Rank 1
    participant Rp as Rank P-1
    Note over R0: parse config
    R0->>R1: MPI_Bcast(config JSON)
    R0->>Rp: MPI_Bcast(config JSON)
    Note over R0,Rp: round 0: seeds routed with Alltoall + Alltoallv
    loop until global pending == 0 or pages >= max
        R0->>Rp: MPI_Allreduce(SUM: pending, pages)
        Note over R0,Rp: local crawl phase: OpenMP team, at most B pages/rank
        R0->>Rp: MPI_Alltoall(batch sizes)
        R0->>Rp: MPI_Alltoallv(URL batches)
        Note over R0,Rp: owners dedup + enqueue received URLs
    end
    Rp->>R0: MPI_Gather(per-rank metrics), MPI_Reduce(totals)
    Note over R0: merge pages/edges files, write summary.json
```

### 2.3 Class diagram (UML)

```mermaid
classDiagram
    direction LR
    class Config {
      +Mode mode
      +int threads
      +vector~string~ seeds
      +fromArgs(argc, argv) Config
      +fromJson(json) Config
      +toJson() json
      +validate()
    }
    class Url {
      +scheme() host() port() path() query()
      +domain() string
      +toString() string
      +parse(string)$ optional~Url~
    }
    class UrlNormalizer {
      +normalize(string) optional~Url~
      +resolve(Url base, string href) optional~Url~
    }
    class IFetcher {
      <<interface>>
      +fetch(url, Resource) FetchResult
    }
    class CurlFetcher {
      -pool of CURL handles
    }
    class MockFetcher
    IFetcher <|.. CurlFetcher
    IFetcher <|.. MockFetcher

    class ILinkExtractor {
      <<interface>>
      +extract(html) ExtractResult
    }
    ILinkExtractor <|.. GumboLinkExtractor
    ILinkExtractor <|.. RegexLinkExtractor

    class IVisitedSet {
      <<interface>>
      +insert(key) bool
      +contains(key) bool
      +memoryBytes() size_t
    }
    class ShardedHashSet {
      -Shard[] shards (mutex + unordered_set, alignas 64)
    }
    class BloomFilter {
      -atomic~uint64~[] words
    }
    IVisitedSet <|.. ShardedHashSet
    IVisitedSet <|.. BloomFilter

    class Frontier {
      +push(UrlItem)
      +pop() optional~UrlItem~
      +taskDone()
      +beginRound(budget)
    }
    class RobotsRules {
      +parse(txt, ua)$ RobotsRules
      +isAllowed(path) bool
    }
    class RobotsCache {
      -map~origin, shared_future~
      +isAllowed(Url) bool
    }
    class DomainRateLimiter {
      +acquire(domain) double
    }
    class Partitioner {
      +owner(Url) int
    }
    class MpiContext {
      RAII MPI_Init_thread / Finalize
    }
    class MpiCommunicator {
      +exchange(Outboxes) vector~UrlItem~
      +allreduceSum() broadcast() gather() reduceSum()
      +serialize(items)$ / deserialize(buf)$
    }
    class Metrics {
      -vector~ThreadMetrics~ (alignas 64)
      +summary() RankMetrics
    }
    class Logger {
      <<singleton>>
      +log(level, msg)
    }
    class ResultWriter {
      +writePage(PageRecord)
      +writeEdges(src, targets)
      +merge(dir, P)$
    }
    class CrawlerNode {
      +accept(items) size_t
      +crawlRound(budget) Outboxes
      -processUrl(item, tid, outbox)
    }
    class DistributedCrawler {
      +run(seeds) double
    }
    class Coordinator {
      +loadConfig() optional~Config~
      +seedOutboxes(Config) Outboxes
      +finish(Config, CrawlerNode, secs)
    }
    class ComponentFactory {
      +makeFetcher(Config)$
      +makeExtractor(Config)$
      +makeVisitedSet(Config)$
    }

    CrawlerNode *-- IFetcher
    CrawlerNode *-- ILinkExtractor
    CrawlerNode *-- IVisitedSet
    CrawlerNode *-- Frontier
    CrawlerNode *-- RobotsCache
    CrawlerNode *-- DomainRateLimiter
    CrawlerNode *-- Partitioner
    CrawlerNode *-- Metrics
    CrawlerNode *-- ResultWriter
    CrawlerNode ..> UrlNormalizer
    RobotsCache ..> RobotsRules
    RobotsCache --> IFetcher
    UrlNormalizer ..> Url
    DistributedCrawler --> CrawlerNode
    DistributedCrawler --> MpiCommunicator
    Coordinator --> MpiCommunicator
    MpiCommunicator ..> MpiContext
    ComponentFactory ..> IFetcher
    ComponentFactory ..> ILinkExtractor
    ComponentFactory ..> IVisitedSet
    CrawlerNode ..> Logger
```

**OOP principles used**

* **Interfaces + polymorphism.** `IFetcher`, `ILinkExtractor` and `IVisitedSet` are
  strategy interfaces chosen at run time by `ComponentFactory` (dependency inversion):
  `CrawlerNode` never names a concrete class, so tests inject `MockFetcher`.
* **RAII everywhere.** `MpiContext` (Init/Finalize), `CurlGlobal`, the pooled curl
  handles (`unique_ptr` with a custom deleter), the gumbo parse tree,
  `lock_guard`/`unique_lock` for every mutex. There is no `new`/`delete` in the code base.
* **Value objects and const-correctness.** `Url` is immutable. Extractors are
  `const` and stateless, and therefore thread-safe by construction.
* **Single responsibility.** One class per `.hpp`/`.cpp`. `CrawlerNode` knows nothing
  about MPI; the round loop (`DistributedCrawler`) and rank-0 duties (`Coordinator`)
  are separate.

### 2.4 Execution modes

One code path serves all four modes. They differ only in `P` (MPI ranks) and `T`
(threads per rank):

| mode | P | T | how |
|---|---|---|---|
| `sequential` | 1 | 1 | `#pragma omp parallel ... if(threads > 1)` skips the team, so this is a fair baseline |
| `openmp` | 1 | T | one round, no artificial round breaks |
| `mpi` | P | 1 | BSP rounds of at most `pages_per_round` pages per rank |
| `hybrid` | P | T | both |

---

## 3. Parallelisation and distribution strategy

### 3.1 Data decomposition: hash partitioning by domain

The URL space is partitioned by `FNV1a(domain) mod P`. We use FNV-1a rather than
`std::hash`, whose value is only guaranteed within one program run; every rank
(possibly a different binary on a different machine) must compute the same owner.

| | Domain partitioning (default) | URL partitioning (`--partition url`) |
|---|---|---|
| Deduplication | owner's visited set is authoritative | same |
| Politeness / robots.txt | one rank per domain, so there is no cross-rank coordination | a domain is split over all ranks, each with its own delay |
| Intra-domain links (most links) | stay local, no communication | almost all cross ranks |
| Load balance | poor when domain sizes are skewed | near-perfect |

We measure this trade-off in §6.4.

### 3.2 Task decomposition inside a rank: dynamic self-scheduling

All threads pull from one shared frontier (`Frontier::pop`). This is effectively
`schedule(dynamic, 1)` on an irregular, growing task set. A static split would be
poor here: fetch latency varies 3× and the task set is unknown in advance. A thread
that receives fast pages simply takes more of them.

### 3.3 Why the BSP / collective design

Asynchronous point-to-point messaging (`MPI_Isend` per URL, probe loops) is
possible, but it has two costs:

* **Per-message overhead.** Every message pays latency and matching costs.
  Batching one message per destination per round amortises this over hundreds of URLs.
* **Distributed termination detection** needs an algorithm such as Dijkstra–Safra
  token passing or message counting, because messages can be in flight.

With collectives, `MPI_Alltoallv` returns only after all batches are delivered.
The `MPI_Allreduce` of frontier sizes that follows therefore sees *all* remaining
work, so termination detection is a single collective. Because every rank sees the
same reduced value, all ranks leave the loop in the same iteration, and none can be
left blocked in a collective.

The cost is synchronisation: a rank with no work idles until the round ends. The
round length (`pages_per_round`) controls this trade-off; see §6.5.

### 3.4 Communication pattern per round

1. **Serialise** each destination's batch into one contiguous buffer. The format is
   length-prefixed binary: `u32 count | (u32 len, bytes, i32 depth)*`. It is O(n),
   safe for any byte, and `deserialize` rejects truncated or corrupt input
   (unit-tested for every truncation point).
2. **`MPI_Alltoall`** exchanges one `int` per pair (the batch size in bytes), so each
   receiver can allocate exactly one receive buffer and compute displacements.
3. **`MPI_Alltoallv`** carries the personalised all-to-all exchange of the batches.
4. **Owner-side deduplication** inserts each received URL into the owner's visited set.
5. **Sender-side cache** (`dedup_outgoing`): a rank remembers which URLs it already
   sent, so a popular URL found many times crosses the network once per sender.
6. **`MPI_Allreduce(SUM)`** over `{pending, pages}` gives termination and the global page limit.

Other collectives: `MPI_Bcast` (config, sent as JSON text so every rank uses
identical settings), `MPI_Gather` (per-rank metrics as one `double[]`), `MPI_Reduce`
(totals) and `MPI_Allreduce(MAX)` (wall time of the slowest rank).

**MPI thread level.** The program uses `MPI_THREAD_FUNNELED`: all MPI calls happen
on the main thread, between OpenMP regions. This avoids the internal locking of
`MPI_THREAD_MULTIPLE`.

---

## 4. Synchronisation mechanisms (what is shared, and how it is protected)

| Shared object | Mechanism | Why this mechanism |
|---|---|---|
| `Frontier` | one `std::mutex` + `condition_variable`; `active_` counter | Blocking pop without busy-waiting. A thread may only quit when the queue is empty **and** no other thread is still processing (`active_ == 0`), because a busy thread may still push new work. Workers push their links *before* `taskDone()`, otherwise others could quit early. |
| `ShardedHashSet` (visited) | lock striping: 64 shards × (mutex + `unordered_set`), each `alignas(64)` | One global lock serialises all threads (measured in §6.6). With N shards, two inserts conflict with probability about 1/N. `alignas(64)` keeps neighbouring shard mutexes off the same cache line (no false sharing). `insert` is one atomic **test-and-set** under one lock acquisition. Separate `contains()` + `insert()` would be a check-then-act race: two threads both see "absent" and both crawl the page. |
| `BloomFilter` (visited) | lock-free: `std::atomic<uint64_t>::fetch_or`, `memory_order_relaxed` | Each bit update is one atomic read-modify-write, so no lock is needed. Relaxed ordering is enough because no other data is published through the filter. |
| `RobotsCache` | mutex + `std::shared_future` ("single-flight") | The first thread asking for a domain inserts a future and downloads **outside** the lock; concurrent askers wait on the same future, so each robots.txt is fetched exactly once (unit-tested with 16 racing threads). |
| `DomainRateLimiter` | mutex, *reservation* pattern | Compute and reserve the next slot under the lock, then `sleep_until` **without** the lock, so threads on other domains are never delayed. |
| Curl handles | mutex-protected handle pool | A `CURL*` must not be used by two threads at once. Borrowing a handle from a pool keeps keep-alive connections (faster than one handle per request) and costs only a push/pop under the lock. `CURLOPT_NOSIGNAL` is set because libcurl's signal-based DNS timeouts are not thread-safe. |
| `ResultWriter`, `Logger` | mutex around the stream write only | Records are formatted *before* taking the lock, keeping the critical section short. |
| Metrics | **no synchronisation**: per-thread `alignas(64)` structs | Each thread writes only its own counters. The master reads them after the region; the implicit barrier at the end of `omp parallel` provides the happens-before edge. Padding prevents false sharing. |
| Remote URLs (outboxes) | **no synchronisation**: one outbox set per thread | Merged by the master after the region. |
| Exceptions | `try/catch` inside the region | An exception escaping an OpenMP block calls `std::terminate`, and a missed `taskDone()` would hang the team. |

### Verification

* **ThreadSanitizer** build (`-DENABLE_TSAN=ON`, `scripts/sanitize.sh`) runs the
  unit tests plus real OpenMP and hybrid-MPI crawls: **no data races in our code**.
  GCC's `libgomp` is not TSan-instrumented, so TSan cannot see OpenMP's fork/join
  synchronisation. `TsanOmpSync` (compiled only under TSan) re-creates exactly those
  edges with acquire/release atomics, and a narrow `race_top:_omp_fn` suppression
  covers the compiler-generated argument-block loads. MPI-internal libraries are
  suppressed by library name only.
* **AddressSanitizer + LeakSanitizer.** The same runs are clean (leaks inside
  `MPI_Init` are suppressed).
* **Unit tests** cover concurrency directly: 8 threads inserting the same 20 000
  keys produce exactly 20 000 "new" results; 8 workers on a self-expanding frontier
  process exactly 2047 items and all terminate; and 1, 2, 4 and 8 threads crawl
  identical page sets.

---

## 5. Experimental setup

* **Machine:** a single Fedora laptop, 4 CPU cores, 15 GB RAM; GCC 16.2 `-O3`
  (Release); OpenMPI 5.0.9 (shared memory). Ranks and threads oversubscribe the
  4 cores. This is acceptable because the workload is latency-bound, but it limits
  the CPU-bound parts (see §7).
* **Workload:** `tools/gen_site.py` builds a synthetic site and `tools/serve.py`
  serves each domain on its own port, adding a uniformly random **50–150 ms**
  latency per request to simulate the network. Real websites were never used for
  benchmarks. The strong-scaling site has 600 pages on 8 domains, 8 random links per
  page (70% intra-domain) plus robots-blocked, PDF, 404 and redirect links.
* **Settings:** politeness delay 0 (otherwise the per-domain delay, not the
  crawler, dominates), robots.txt on, Gumbo extractor, 64-shard visited set,
  domain partitioning, `pages_per_round` = 256 unless varied (§6.5).
* **Repetitions:** every configuration was run 3 times; the tables report means
  (± standard deviation for time).
* **Metrics:** speedup `S = T_seq / T_p`, efficiency `E = S / (P·T)`,
  Karp–Flatt experimentally determined serial fraction `e = (1/S − 1/p)/(1 − 1/p)`,
  load imbalance `max_rank_pages / mean_rank_pages`, thread idle fraction, sync wait
  (time in `MPI_Alltoall`/`MPI_Allreduce`, mostly waiting for the slowest rank) and
  communication volume (URLs, bytes, batches).

---

## 6. Results

Full numbers: [`results/summary.md`](../results/summary.md); raw data:
[`results/bench.csv`](../results/bench.csv). Every configuration found the same
**600 HTML pages** (`pages_ok = 600` in all 36 strong-scaling runs). The total
number of fetch attempts varies between 667 and 669, because which of the
redirecting `/old*.html` URLs gets fetched before its target is timing-dependent.

### 6.1 Strong scaling (fixed 600-page site, latency 50–150 ms)

![speedup](../results/speedup.png)

| config (P×T) | workers | time (s) | speedup | efficiency | Karp–Flatt e | load imbalance |
|---|---|---|---|---|---|---|
| sequential 1×1 | 1 | 73.60 ± 0.50 | 1.00 | 1.00 | – | 1.00 |
| OpenMP 1×2 | 2 | 37.02 | 1.99 | 0.99 | 0.006 | 1.00 |
| OpenMP 1×4 | 4 | 18.72 | 3.93 | 0.98 | 0.006 | 1.00 |
| OpenMP 1×8 | 8 | 9.49 | **7.76** | 0.97 | 0.004 | 1.00 |
| MPI 2×1 | 2 | 52.78 | 1.39 | 0.70 | 0.434 | 1.25 |
| MPI 4×1 | 4 | 45.32 | 1.62 | 0.41 | 0.488 | 2.01 |
| hybrid 2×2 | 4 | 27.16 | 2.71 | 0.68 | 0.159 | 1.25 |
| hybrid 2×4 | 8 | 13.67 | 5.38 | 0.67 | 0.069 | 1.25 |
| hybrid 2×8 | 16 | 7.13 | 10.33 | 0.65 | 0.037 | 1.25 |
| hybrid 4×2 | 8 | 22.73 | 3.24 | 0.40 | 0.210 | 2.01 |
| hybrid 4×4 | 16 | 11.70 | 6.29 | 0.39 | 0.103 | 2.01 |
| hybrid 4×8 | 32 | 6.10 | **12.08** | 0.38 | 0.053 | 2.01 |

![efficiency](../results/efficiency.png)
![throughput](../results/throughput.png)

**Observations**

1. **OpenMP scales almost perfectly** (97–99% efficiency up to 8 threads on 4
   cores). Threads spend most of their time blocked on the network, so 8 threads on
   4 cores still overlap 8 requests. Thread idle time is 0.6–3.3%: dynamic
   self-scheduling from the shared frontier keeps every thread busy.
2. **Highest throughput: hybrid 4×8**, at 110 pages/s versus 9.1 sequential (12.1×).
3. **Pure MPI scales poorly on this site** (1.62× on 4 ranks). The reason is load
   imbalance, not communication (§6.3, §6.4).
4. At the same number of workers, **shared memory beats distribution** on one node:
   4 workers give 3.93× (OpenMP 1×4) > 2.71× (hybrid 2×2) > 1.62× (MPI 4×1).
   Threads share one frontier, so balance is perfect. Ranks receive a *static*
   share of the domains and cannot steal work.

### 6.2 Amdahl's law

Amdahl: `S(p) = 1 / (s + (1−s)/p)`. The Karp–Flatt metric estimates the
effective serial fraction `s` from the measured speedups:

* **OpenMP:** `e ≈ 0.004–0.006`, so the serial part is about 0.5% (config parsing,
  start-up, merging result files, and the BFS "ramp-up" when the frontier still holds
  only the seed). Amdahl's upper bound is then `1/s ≈ 200×`. With 8 threads we are
  far from that limit, so thread scaling could continue. The practical limits are
  CPU for parsing (4 cores), the test server, and politeness (requests per domain).
* **MPI / hybrid:** `e` is large (0.43–0.49 for pure MPI) and **grows with P but
  shrinks with T**. A constant e would indicate a genuinely serial part. Because it
  grows with P, the "serial fraction" here is an **overhead that scales with the
  number of ranks: load imbalance plus BSP synchronisation.** Section 6.3 quantifies it.

### 6.3 Where the distributed overhead comes from: imbalance, not communication

With domain partitioning, a rank's work is fixed by which domains hash to it. The
8 equal domains of the strong-scaling site landed as **1 / 4 / 2 / 1 domains** on
ranks 0–3, i.e. **83 / 335 / 167 / 83 pages** (imbalance 2.01). With 2 ranks the
split was 5 / 3 domains (imbalance 1.25). Hashing few large items into few bins
is coarse-grained: the expected maximum load of 8 balls in 4 bins is well above the
mean.

The slowest rank determines the run time, so the best possible speedup is
`workers / imbalance`:

| config | ideal speedup | imbalance-bounded | measured | measured / bound |
|---|---|---|---|---|
| MPI 2×1 | 2 | 1.60 | 1.39 | 0.87 |
| MPI 4×1 | 4 | 1.99 | 1.62 | 0.81 |
| hybrid 2×8 | 16 | 12.8 | 10.33 | 0.81 |
| hybrid 4×8 | 32 | 15.9 | 12.08 | 0.76 |

Imbalance alone explains about half of the efficiency loss at P = 4. The rest is
the BSP effect: a URL for another rank is delivered only at the end of the round,
and the crawl starts from one seed on one rank, so other ranks are idle in the
first round.

**Communication volume is tiny.** A whole 4-rank crawl sends 866 URLs in about
36 KB of batches. The time measured in `MPI_Alltoall`/`Allreduce` (up to 36 s on
the least-loaded rank) is almost entirely **waiting for the busiest rank**, not
data transfer. Batching keeps message count low: 4 ranks need only ~12 batches per
round regardless of how many URLs they carry.

### 6.4 Load imbalance experiment: skewed domains, domain vs URL partitioning

Site: 600 pages, 12 domains whose sizes follow a Zipf (s = 1.2) distribution, as
on the real web, where a few domains are huge. Hybrid 4×4, 3 runs each.

![load balance](../results/load_balance.png)

| site / partitioning | pages per rank | imbalance | time (s) | URLs sent | KB sent |
|---|---|---|---|---|---|
| uniform, domain | 83 / 335 / 167 / 83 | 2.01 | 11.70 | 866 | 36 |
| Zipf 1.2, domain | 256 / 15 / 123 / 283 | 1.67 | 14.19 | 816 | 34 |
| Zipf 1.2, **URL** | 179 / 166 / 173 / 159 | **1.06** | **9.87** | 1686 | 71 |

URL partitioning gives near-perfect balance and is **30% faster**, at the price of
**twice the communication**: most links now cross ranks. On this testbed that trade
is clearly worth it, because 35 KB is negligible next to seconds of network latency.
It costs politeness, though. A domain is now contacted by all ranks, each with its
own rate limiter and robots.txt cache, so the aggregate request rate per domain is
up to P times the intended one. Domain partitioning remains the right default for
a *polite* crawler. Better balancing options are listed in §8.

### 6.5 BSP round length (`pages_per_round`, hybrid 4×4)

![round length](../results/round_length.png)

| pages / rank / round | time (s) | rounds | thread idle |
|---|---|---|---|
| 8 | 13.04 | 42 | 9.4% |
| 32 | 11.31 | 11 | 3.5% |
| **128** | **10.62** | 3 | 1.4% |
| 512 | 16.11 | 2 | 0.7% |

This is a classic granularity trade-off:

* **Rounds too short (8):** 42 synchronisations, and in every round the team
  waits for its slowest fetch (the round "tail"). Thread idle time rises to 9.4%.
* **Rounds too long (512):** URLs discovered for other ranks are held back until
  the round ends. The rank owning the seed crawls almost its whole domain set alone
  while the others sit idle, so the critical path gets longer (+52%).
* The sweet spot is around 128 pages per round. The default of 256 is close to it
  on this site.

### 6.6 Lock contention: visited-set implementations

Micro-benchmark: 500 000 URLs, each inserted twice, contiguous `schedule(static)` slices.

![visited set](../results/visited_set.png)

| threads | global lock (Mops/s) | 64 shards (Mops/s) | Bloom, lock-free (Mops/s) |
|---|---|---|---|
| 1 | 1.69 | 1.93 | 3.86 |
| 2 | 1.13 | 1.95 | 5.31 |
| 4 | 0.72 | 2.79 | 7.27 |
| 8 | 0.70 | 4.35 | 7.27 |
| memory | 53.5 MB | 53.1 MB | **0.9 MB** (59× smaller) |

* **A single lock gets *slower* with more threads** (−59% at 8 threads). Every
  insert serialises on one mutex, and the mutex's cache line bounces between cores.
  This is lock contention made visible.
* **Lock striping** (64 shards) scales instead: 4.35 Mops/s at 8 threads, 6.2× the global lock at the same thread count.
* **The Bloom filter** is fastest and 59× smaller, but it is approximate:
  * 54 of 500 000 new keys were false positives (0.011%, under the 0.1% target).
    In a crawler, each would be a page never crawled.
  * In the 4-thread run, two threads inserted the *same* keys at the same moment
    (the static schedule aligned the two halves). 89 549 duplicate inserts were
    reported as "new", which is the documented race of a lock-free Bloom insert. In a
    crawler this means a rare duplicate fetch, which is harmless; the exact sets
    never did this (always exactly 500 000).
* **Inside a real crawl the choice does not matter for speed.** Sharded vs Bloom took
  13.83 s vs 13.87 s, because about 10 set operations per page are negligible
  next to a 100 ms fetch. Memory only favours the Bloom filter at scale: it is
  sized up front (1 M expected URLs, 3.5 MB), while the exact set held about 1 300
  URLs in 83 KB. For a billion-URL crawl the Bloom filter (≈1.8 GB at 0.1% FP rather
  than ≈100 GB) is the only option that fits in RAM.

### 6.7 Weak scaling (Gustafson's law)

The work grows with the machine: `max_pages = 60 × workers` on a 1 920-page,
16-domain site.

![weak scaling](../results/weak_scaling.png)

| workers (config) | pages | time (s) | scaled speedup | weak efficiency T1/TN |
|---|---|---|---|---|
| 1 (sequential) | 60 | 7.63 | 1.00 | 1.00 |
| 2 (OpenMP 1×2) | 120 | 7.30 | 2.09 | 1.05 |
| 4 (hybrid 2×2) | 240 | 10.45 | 2.92 | 0.73 |
| 8 (hybrid 2×4) | 480 | 9.98 | 6.12 | 0.76 |
| 16 (hybrid 4×4) | 961 | 11.77 | **10.39** | 0.65 |

Gustafson: `S_scaled(p) = p − s·(p − 1)`. Because the serial part stays roughly
constant while the parallel work grows, scaled speedup keeps growing (10.4 at 16
workers). It is much better than the strong-scaling speedup for 4 ranks on the
small site (6.3). The gap to the ideal again comes from the per-rank overheads of
§6.3 (static domain imbalance plus the BFS ramp-up from one seed), which are paid
once per run and amortise as the problem grows. This is exactly Gustafson's point:
**distributed crawling pays off for large crawls**, not small ones.

---

## 7. Discussion

* **Why does it scale at all on 4 cores?** The workload is latency-bound
  (I/O parallelism): about 110 ms waiting vs about 0.3 ms CPU per page. Threads beyond
  the core count still help, because a blocked thread does not use a core. Throughput
  stops growing only when a resource saturates: CPU (parsing, TLS), the server, or
  the politeness limit per domain.
* **Threads vs processes.** On one node, threads are strictly better here: a shared
  frontier gives automatic load balance, and there is no serialisation. MPI pays off
  when the crawl spans machines, because it brings more NICs, IP addresses, DNS
  resolvers and memory for the visited set. The recommended deployment is
  *few ranks per node × many threads* (hybrid), which is our best configuration.
* **Communication overhead** is negligible for bandwidth (KB per round) thanks to
  batching and sender-side deduplication. It matters only as a synchronisation point.
* **Synchronisation overhead** inside a rank is small (thread idle ≤ 3.3% with
  default settings). Measured lock contention is real (§6.6), but irrelevant at
  crawl rates of about 100 pages/s.

---

## 8. Limitations and future work

**Limitations**

1. **Static, hash-based load balance.** Results depend on how few large domains
   hash onto ranks (imbalance up to 2.0 even with equal domain sizes).
2. **The BSP barrier** makes every rank wait for the slowest one each round, and a
   discovered URL waits up to one round before it reaches its owner.
3. **All experiments ran on one 4-core machine** with oversubscribed ranks and
   threads. There was no real network between ranks and no real DNS or TLS costs at
   scale.
4. **Head-of-line blocking in politeness.** A thread that has to wait for a
   domain's delay sleeps instead of fetching another domain.
5. **In-memory state only.** The visited set and frontier are not persisted, so a
   crashed rank loses its share (no fault tolerance), and memory bounds the crawl
   size (the Bloom filter mitigates this).
6. **Per-rank result files are merged by rank 0** through a shared filesystem
   (true on one machine or with NFS).

**Future work**

* **Better balance.** Consistent hashing with many virtual nodes per rank; dynamic
  domain re-assignment or work stealing of whole domains between rounds, driven by
  the per-rank frontier sizes the Allreduce already collects.
* **Asynchronous communication.** `MPI_Ineighbor_alltoallv` or one-sided RMA to
  overlap the exchange with crawling, with a proper distributed termination
  detection algorithm (e.g. Safra's), to remove the round barrier.
* **Domain-aware scheduling.** Per-domain sub-queues so threads pick a domain whose
  politeness slot is free (removes head-of-line blocking), and `curl_multi` event
  loops (thousands of connections per thread).
* **Persistence and fault tolerance.** Checkpoint frontier and visited set (RocksDB),
  and use MPI ULFM to survive rank failures.
* **Content features.** Near-duplicate detection (SimHash), sitemap.xml, and
  `<meta name="robots">` support.

---

## 9. How to reproduce

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
ctest --test-dir build          # unit + end-to-end tests
scripts/sanitize.sh             # ASan + TSan
scripts/benchmark.sh            # about 50 min on a 4-core laptop -> results/bench.csv
python3 scripts/plot.py         # -> results/*.png, results/summary.md
```
