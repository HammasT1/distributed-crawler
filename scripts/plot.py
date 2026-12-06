#!/usr/bin/env python3
"""Turn results/bench.csv (+ visited_bench.csv) into PNG charts and a
markdown summary table (results/summary.md).

Charts:
  speedup.png        strong-scaling speedup vs #workers (ranks x threads) + ideal
  efficiency.png     parallel efficiency = speedup / workers
  throughput.png     pages/s for every configuration
  load_balance.png   pages crawled per rank: uniform site, skewed site (domain vs url partitioning)
  weak_scaling.png   Gustafson scaled speedup (work grows with workers)
  round_length.png   BSP pages-per-round vs elapsed time and sync wait
  visited_set.png    visited-set micro-benchmark: throughput vs threads
usage: python3 scripts/plot.py [results-dir]
"""
import csv
import math
import os
import statistics as st
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

RES = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "results")
RES = os.path.abspath(RES)

# Validated categorical palette (fixed order; never cycled).
BLUE, ORANGE, AQUA, YELLOW, MAGENTA = "#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac"
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"

plt.rcParams.update({
    "figure.dpi": 130, "savefig.dpi": 130, "font.size": 10,
    "axes.edgecolor": INK2, "axes.labelcolor": INK2, "xtick.color": INK2, "ytick.color": INK2,
    "axes.spines.top": False, "axes.spines.right": False,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8,
    "axes.titlesize": 12, "axes.titleweight": "bold", "axes.titlecolor": INK,
    "legend.frameon": False, "lines.linewidth": 2, "lines.markersize": 8,
})


def load(name):
    path = os.path.join(RES, name)
    if not os.path.exists(path):
        return []
    with open(path) as f:
        return list(csv.DictReader(f))


def mean_sd(xs):
    xs = [float(x) for x in xs]
    return (st.mean(xs), st.stdev(xs) if len(xs) > 1 else 0.0)


def save(fig, name):
    fig.tight_layout()
    fig.savefig(os.path.join(RES, name))
    plt.close(fig)
    print("wrote", os.path.join(RES, name))


def end_label(ax, x, y, text, color):
    ax.annotate(text, (x, y), xytext=(6, 0), textcoords="offset points",
                va="center", fontsize=9, color=INK)  # text in ink; the line carries the colour


rows = load("bench.csv")
md = ["# Benchmark summary", ""]

# ------------------------------------------------------------------ strong scaling
strong = [r for r in rows if r["experiment"] == "strong"]
if strong:
    groups = defaultdict(list)
    for r in strong:
        groups[(r["mode"], int(r["ranks"]), int(r["threads"]))].append(r)
    base = mean_sd([r["elapsed_s"] for r in groups[("sequential", 1, 1)]])[0]

    stats = {}
    for key, rs in groups.items():
        t, sd = mean_sd([r["elapsed_s"] for r in rs])
        w = key[1] * key[2]
        s = base / t
        e = s / w
        kf = ((1 / s - 1 / w) / (1 - 1 / w)) if w > 1 else float("nan")  # Karp-Flatt serial fraction
        stats[key] = dict(t=t, sd=sd, w=w, s=s, e=e, kf=kf,
                          pps=mean_sd([r["pages_per_sec"] for r in rs])[0],
                          pages=mean_sd([r["pages"] for r in rs])[0],
                          imb=mean_sd([r["load_imbalance"] for r in rs])[0],
                          idle=mean_sd([r["idle_frac"] for r in rs])[0],
                          sync=mean_sd([r["sync_wait_ms_max"] for r in rs])[0],
                          urls=mean_sd([r["urls_sent"] for r in rs])[0],
                          kb=mean_sd([r["bytes_sent"] for r in rs])[0] / 1024,
                          n=len(rs))

    families = [  # (label, colour, marker, predicate)
        ("OpenMP (1 rank × T threads)", BLUE, "o", lambda k: k[0] in ("sequential", "openmp")),
        ("MPI (P ranks × 1 thread)", ORANGE, "s", lambda k: k[0] == "mpi" or k == ("sequential", 1, 1)),
        ("Hybrid, 2 ranks × T", AQUA, "^", lambda k: k[0] == "hybrid" and k[1] == 2),
        ("Hybrid, 4 ranks × T", YELLOW, "D", lambda k: k[0] == "hybrid" and k[1] == 4),
    ]
    maxw = max(v["w"] for v in stats.values())

    for metric, fname, ylabel, title in [
        ("s", "speedup.png", "Speedup  T(sequential) / T(config)", "Strong scaling: speedup"),
        ("e", "efficiency.png", "Efficiency  speedup / workers", "Strong scaling: parallel efficiency"),
    ]:
        fig, ax = plt.subplots(figsize=(7.5, 4.8))
        if metric == "s":
            ax.plot([1, maxw], [1, maxw], ls="--", lw=1.2, color=INK2, label="Ideal (linear)")
        else:
            ax.axhline(1.0, ls="--", lw=1.2, color=INK2, label="Ideal")
        for label, color, marker, pred in families:
            pts = sorted((v["w"], v[metric]) for k, v in stats.items() if pred(k))
            if len(pts) < 2:
                continue
            xs, ys = zip(*pts)
            ax.plot(xs, ys, color=color, marker=marker, label=label,
                    markeredgecolor="white", markeredgewidth=1.5)
            end_label(ax, xs[-1], ys[-1], f"{ys[-1]:.1f}" + ("×" if metric == "s" else ""), color)
        ax.set_xscale("log", base=2)
        ax.set_xticks([1, 2, 4, 8, 16, 32])
        ax.set_xticklabels(["1", "2", "4", "8", "16", "32"])
        ax.set_xlabel("Workers (ranks × threads)")
        ax.set_ylabel(ylabel)
        ax.set_title(title, loc="left")
        if metric == "e":
            ax.set_ylim(0, 1.15)
        ax.legend(loc="upper left", fontsize=9)
        save(fig, fname)

    # throughput bars
    order = sorted(stats, key=lambda k: (stats[k]["w"], k[1]))
    fig, ax = plt.subplots(figsize=(9, 4.6))
    fam_color = {"sequential": INK2, "openmp": BLUE, "mpi": ORANGE}
    xs = range(len(order))
    colors = [fam_color.get(k[0], AQUA if k[1] == 2 else YELLOW) for k in order]
    vals = [stats[k]["pps"] for k in order]
    ax.bar(xs, vals, color=colors, width=0.72, edgecolor="white", linewidth=2)
    for i, k in enumerate(order):
        ax.text(i, vals[i], f"{vals[i]:.0f}", ha="center", va="bottom", fontsize=8, color=INK)
    ax.set_xticks(list(xs))
    ax.set_xticklabels([f"{k[0]}\n{k[1]}×{k[2]}" for k in order], fontsize=8)
    ax.set_ylabel("Pages / second")
    ax.set_title("Throughput by configuration (ranks × threads)", loc="left")
    ax.grid(axis="x", visible=False)
    from matplotlib.patches import Patch
    ax.legend(handles=[Patch(color=c, label=l) for l, c in
                       [("sequential", INK2), ("OpenMP", BLUE), ("MPI", ORANGE),
                        ("hybrid 2 ranks", AQUA), ("hybrid 4 ranks", YELLOW)]],
              loc="upper left", fontsize=8)
    save(fig, "throughput.png")

    md += ["## Strong scaling", "",
           f"Baseline (sequential) time: **{base:.2f} s**. Mean of {stats[('sequential', 1, 1)]['n']} runs per row.", "",
           "| mode | ranks | threads | workers | time (s) ± sd | pages/s | speedup | efficiency | Karp-Flatt e | load imbalance | thread idle | max sync wait (ms) | URLs sent | KB sent |",
           "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for k in order:
        v = stats[k]
        kf = "–" if math.isnan(v["kf"]) else f"{v['kf']:.3f}"
        md.append(f"| {k[0]} | {k[1]} | {k[2]} | {v['w']} | {v['t']:.2f} ± {v['sd']:.2f} | {v['pps']:.1f} | "
                  f"{v['s']:.2f} | {v['e']:.2f} | {kf} | {v['imb']:.2f} | {v['idle']*100:.1f}% | "
                  f"{v['sync']:.0f} | {v['urls']:.0f} | {v['kb']:.1f} |")
    md.append("")

# ------------------------------------------------------------------ load balance
skew = [r for r in rows if r["experiment"] == "skew"]
uni = [r for r in strong if r["mode"] == "hybrid" and r["ranks"] == "4" and r["threads"] == "4"]
if skew or uni:
    series = []
    if uni:
        series.append(("Uniform site, domain partitioning", BLUE, uni))
    for part, color in (("domain", ORANGE), ("url", AQUA)):
        rs = [r for r in skew if r["partition"] == part]
        if rs:
            series.append((f"Skewed site (Zipf 1.2), {part} partitioning", color, rs))
    fig, ax = plt.subplots(figsize=(8, 4.6))
    nr = 4
    width = 0.8 / len(series)
    md += ["## Load balance (hybrid 4 ranks × 4 threads)", "",
           "| site / partitioning | pages per rank (mean) | imbalance max/mean | time (s) | URLs sent | KB sent |",
           "|---|---|---|---|---|---|"]
    for i, (label, color, rs) in enumerate(series):
        per = [[float(x) for x in r["per_rank_pages"].split(";")] for r in rs]
        means = [st.mean(col) for col in zip(*per)]
        xs = [j + (i - (len(series) - 1) / 2) * width for j in range(nr)]
        ax.bar(xs, means, width=width, color=color, label=label, edgecolor="white", linewidth=2)
        md.append(f"| {label} | {' / '.join(f'{m:.0f}' for m in means)} | "
                  f"{mean_sd([r['load_imbalance'] for r in rs])[0]:.2f} | {mean_sd([r['elapsed_s'] for r in rs])[0]:.2f} | "
                  f"{mean_sd([r['urls_sent'] for r in rs])[0]:.0f} | {mean_sd([r['bytes_sent'] for r in rs])[0]/1024:.1f} |")
    ax.set_xticks(range(nr))
    ax.set_xticklabels([f"rank {j}" for j in range(nr)])
    ax.set_ylabel("Pages crawled")
    ax.set_title("Load balance across ranks", loc="left")
    ax.grid(axis="x", visible=False)
    ax.legend(fontsize=8, loc="upper right")
    save(fig, "load_balance.png")
    md.append("")

# ------------------------------------------------------------------ weak scaling
weak = [r for r in rows if r["experiment"] == "weak"]
if weak:
    g = defaultdict(list)
    for r in weak:
        g[int(r["workers"])].append(r)
    w1 = mean_sd([r["pages_per_sec"] for r in g[1]])[0]
    t1 = mean_sd([r["elapsed_s"] for r in g[1]])[0]
    ws = sorted(g)
    scaled = [mean_sd([r["pages_per_sec"] for r in g[w]])[0] / w1 for w in ws]
    weff = [t1 / mean_sd([r["elapsed_s"] for r in g[w]])[0] for w in ws]
    fig, ax = plt.subplots(figsize=(7.5, 4.6))
    ax.plot(ws, ws, ls="--", lw=1.2, color=INK2, label="Ideal (Gustafson, s = 0)")
    ax.plot(ws, scaled, color=BLUE, marker="o", markeredgecolor="white", markeredgewidth=1.5,
            label="Measured scaled speedup")
    end_label(ax, ws[-1], scaled[-1], f"{scaled[-1]:.1f}×", BLUE)
    ax.set_xscale("log", base=2)
    ax.set_xticks(ws)
    ax.set_xticklabels([str(w) for w in ws])
    ax.set_xlabel("Workers (work per worker held constant)")
    ax.set_ylabel("Scaled speedup  (throughput / sequential throughput)")
    ax.set_title("Weak scaling (Gustafson's law)", loc="left")
    ax.legend(loc="upper left", fontsize=9)
    save(fig, "weak_scaling.png")
    md += ["## Weak scaling", "", "| workers | pages | time (s) | pages/s | scaled speedup | weak efficiency T1/TN |",
           "|---|---|---|---|---|---|"]
    for w, s_, e_ in zip(ws, scaled, weff):
        md.append(f"| {w} | {mean_sd([r['pages'] for r in g[w]])[0]:.0f} | {mean_sd([r['elapsed_s'] for r in g[w]])[0]:.2f} | "
                  f"{mean_sd([r['pages_per_sec'] for r in g[w]])[0]:.1f} | {s_:.2f} | {e_:.2f} |")
    md.append("")

# ------------------------------------------------------------------ round length
rnd = [r for r in rows if r["experiment"] == "round"]
if rnd:
    g = defaultdict(list)
    for r in rnd:
        g[int(r["pages_per_round"])].append(r)
    ks = sorted(g)
    fig, axes = plt.subplots(1, 2, figsize=(10, 4.2))
    for ax, field, ylabel, title, color, scale in [
        (axes[0], "elapsed_s", "Elapsed time (s)", "Crawl time", BLUE, 1),
        (axes[1], "rounds", "BSP rounds", "Number of rounds (collectives)", ORANGE, 1)]:
        vals = [mean_sd([r[field] for r in g[k]])[0] * scale for k in ks]
        ax.plot(ks, vals, color=color, marker="o", markeredgecolor="white", markeredgewidth=1.5)
        for k, v in zip(ks, vals):
            ax.annotate(f"{v:.1f}" if field == "elapsed_s" else f"{v:.0f}", (k, v),
                        xytext=(0, 8), textcoords="offset points", ha="center", fontsize=8, color=INK)
        ax.set_xscale("log", base=2)
        ax.set_xticks(ks)
        ax.set_xticklabels([str(k) for k in ks])
        ax.set_xlabel("Pages per rank per round")
        ax.set_ylabel(ylabel)
        ax.set_title(title, loc="left")
    fig.suptitle("BSP round length (hybrid 4 × 4)", x=0.01, ha="left", fontweight="bold", color=INK)
    save(fig, "round_length.png")
    md += ["## BSP round length (hybrid 4×4)", "", "| pages/round | time (s) | rounds | max sync wait (ms) | thread idle |",
           "|---|---|---|---|---|"]
    for k in ks:
        md.append(f"| {k} | {mean_sd([r['elapsed_s'] for r in g[k]])[0]:.2f} | {mean_sd([r['rounds'] for r in g[k]])[0]:.0f} | "
                  f"{mean_sd([r['sync_wait_ms_max'] for r in g[k]])[0]:.0f} | {mean_sd([r['idle_frac'] for r in g[k]])[0]*100:.1f}% |")
    md.append("")

# ------------------------------------------------------------------ visited set
vis = [r for r in rows if r["experiment"] == "visited"]
if vis:
    md += ["## Visited set inside a crawl (hybrid 2×4)", "", "| visited set | pages ok | time (s) | memory (KB, all ranks) |",
           "|---|---|---|---|"]
    for v in ("sharded", "bloom"):
        rs = [r for r in vis if r["visited"] == v]
        if rs:
            md.append(f"| {v} | {mean_sd([r['pages_ok'] for r in rs])[0]:.0f} | {mean_sd([r['elapsed_s'] for r in rs])[0]:.2f} | "
                      f"{mean_sd([r['visited_bytes'] for r in rs])[0]/1024:.0f} |")
    md.append("")

vb = load("visited_bench.csv")
if vb:
    fig, ax = plt.subplots(figsize=(7.5, 4.6))
    names = [("global-lock", "Single global lock", ORANGE, "s"),
             ("sharded-64", "Sharded set, 64 locks", BLUE, "o"),
             ("bloom-1e-3", "Bloom filter (lock-free)", AQUA, "^")]
    md += ["## Visited-set micro-benchmark (500k keys, each inserted twice)", "",
           "| implementation | threads | Mops/s | memory (MB) | keys reported new |", "|---|---|---|---|---|"]
    for key, label, color, marker in names:
        rs = [r for r in vb if r["impl"] == key]
        xs = [int(r["threads"]) for r in rs]
        ys = [float(r["mops"]) for r in rs]
        mem = float(rs[0]["memory_bytes"]) / 1e6
        ax.plot(xs, ys, color=color, marker=marker, markeredgecolor="white", markeredgewidth=1.5,
                label=f"{label} ({mem:.1f} MB)")
        end_label(ax, xs[-1], ys[-1], f"{ys[-1]:.1f}", color)
        for r in rs:
            md.append(f"| {key} | {r['threads']} | {float(r['mops']):.2f} | {float(r['memory_bytes'])/1e6:.2f} | {r['new_reported']} |")
    ax.set_xscale("log", base=2)
    ax.set_xticks([1, 2, 4, 8])
    ax.set_xticklabels(["1", "2", "4", "8"])
    ax.set_xlabel("Threads")
    ax.set_ylabel("Million inserts / second")
    ax.set_title("Visited-set throughput under contention", loc="left")
    ax.legend(loc="upper left", fontsize=9)
    save(fig, "visited_set.png")
    md.append("")

with open(os.path.join(RES, "summary.md"), "w") as f:
    f.write("\n".join(md) + "\n")
print("wrote", os.path.join(RES, "summary.md"))
