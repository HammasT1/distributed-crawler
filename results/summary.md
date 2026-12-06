# Benchmark summary

## Strong scaling

Baseline (sequential) time: **73.60 s**. Mean of 3 runs per row.

| mode | ranks | threads | workers | time (s) ± sd | pages/s | speedup | efficiency | Karp-Flatt e | load imbalance | thread idle | max sync wait (ms) | URLs sent | KB sent |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| sequential | 1 | 1 | 1 | 73.60 ± 0.50 | 9.1 | 1.00 | 1.00 | – | 1.00 | 0.0% | 0 | 0 | 0.0 |
| openmp | 1 | 2 | 2 | 37.02 ± 0.37 | 18.1 | 1.99 | 0.99 | 0.006 | 1.00 | 0.6% | 0 | 0 | 0.0 |
| mpi | 2 | 1 | 2 | 52.78 ± 0.76 | 12.7 | 1.39 | 0.70 | 0.434 | 1.25 | 0.0% | 26104 | 464 | 19.4 |
| openmp | 1 | 4 | 4 | 18.72 ± 0.07 | 35.6 | 3.93 | 0.98 | 0.006 | 1.00 | 1.3% | 0 | 0 | 0.0 |
| hybrid | 2 | 2 | 4 | 27.16 ± 0.46 | 24.6 | 2.71 | 0.68 | 0.159 | 1.25 | 0.5% | 13553 | 464 | 19.4 |
| mpi | 4 | 1 | 4 | 45.32 ± 0.72 | 14.7 | 1.62 | 0.41 | 0.488 | 2.01 | 0.0% | 36250 | 866 | 36.3 |
| openmp | 1 | 8 | 8 | 9.49 ± 0.11 | 70.4 | 7.76 | 0.97 | 0.004 | 1.00 | 3.3% | 0 | 0 | 0.0 |
| hybrid | 2 | 4 | 8 | 13.67 ± 0.35 | 48.9 | 5.38 | 0.67 | 0.069 | 1.25 | 1.5% | 6845 | 464 | 19.4 |
| hybrid | 4 | 2 | 8 | 22.73 ± 0.27 | 29.4 | 3.24 | 0.40 | 0.210 | 2.01 | 0.3% | 18237 | 866 | 36.3 |
| hybrid | 2 | 8 | 16 | 7.13 ± 0.11 | 93.8 | 10.33 | 0.65 | 0.037 | 1.25 | 3.1% | 3609 | 464 | 19.4 |
| hybrid | 4 | 4 | 16 | 11.70 ± 0.07 | 57.1 | 6.29 | 0.39 | 0.103 | 2.01 | 1.0% | 9294 | 866 | 36.3 |
| hybrid | 4 | 8 | 32 | 6.10 ± 0.08 | 109.7 | 12.08 | 0.38 | 0.053 | 2.01 | 2.7% | 4771 | 866 | 36.3 |

## Load balance (hybrid 4 ranks × 4 threads)

| site / partitioning | pages per rank (mean) | imbalance max/mean | time (s) | URLs sent | KB sent |
|---|---|---|---|---|---|
| Uniform site, domain partitioning | 83 / 335 / 167 / 83 | 2.01 | 11.70 | 866 | 36.3 |
| Skewed site (Zipf 1.2), domain partitioning | 256 / 15 / 123 / 283 | 1.67 | 14.19 | 816 | 34.2 |
| Skewed site (Zipf 1.2), url partitioning | 179 / 166 / 173 / 159 | 1.06 | 9.87 | 1686 | 70.7 |

## Weak scaling

| workers | pages | time (s) | pages/s | scaled speedup | weak efficiency T1/TN |
|---|---|---|---|---|---|
| 1 | 60 | 7.63 | 7.9 | 1.00 | 1.00 |
| 2 | 120 | 7.30 | 16.4 | 2.09 | 1.05 |
| 4 | 240 | 10.45 | 23.0 | 2.92 | 0.73 |
| 8 | 480 | 9.98 | 48.1 | 6.12 | 0.76 |
| 16 | 961 | 11.77 | 81.7 | 10.39 | 0.65 |

## BSP round length (hybrid 4×4)

| pages/round | time (s) | rounds | max sync wait (ms) | thread idle |
|---|---|---|---|---|
| 8 | 13.04 | 42 | 12711 | 9.4% |
| 32 | 11.31 | 11 | 11178 | 3.5% |
| 128 | 10.62 | 3 | 10591 | 1.4% |
| 512 | 16.11 | 2 | 16097 | 0.7% |

## Visited set inside a crawl (hybrid 2×4)

| visited set | pages ok | time (s) | memory (KB, all ranks) |
|---|---|---|---|
| sharded | 600 | 13.83 | 83 |
| bloom | 600 | 13.87 | 3510 |

## Visited-set micro-benchmark (500k keys, each inserted twice)

| implementation | threads | Mops/s | memory (MB) | keys reported new |
|---|---|---|---|---|
| global-lock | 1 | 1.69 | 53.54 | 500000 |
| global-lock | 2 | 1.13 | 53.54 | 500000 |
| global-lock | 4 | 0.72 | 53.54 | 500000 |
| global-lock | 8 | 0.70 | 53.54 | 500000 |
| sharded-64 | 1 | 1.93 | 53.11 | 500000 |
| sharded-64 | 2 | 1.95 | 53.11 | 500000 |
| sharded-64 | 4 | 2.79 | 53.11 | 500000 |
| sharded-64 | 8 | 4.35 | 53.11 | 500000 |
| bloom-1e-3 | 1 | 3.86 | 0.90 | 499946 |
| bloom-1e-3 | 2 | 5.31 | 0.90 | 499946 |
| bloom-1e-3 | 4 | 7.27 | 0.90 | 589549 |
| bloom-1e-3 | 8 | 7.27 | 0.90 | 499949 |

