#!/usr/bin/env python3
"""Generate the animated SVGs used by the top-level README.md.

  assets/banner.svg    hero banner: 4 MPI ranks exchanging URL packets
  assets/pipeline.svg  the BSP round loop (Allreduce -> OpenMP crawl -> Alltoallv)
  assets/terminal.svg  a terminal typing the run steps, with real crawler output

The animations use SVG SMIL (<animate>, <animateMotion>), which browsers play
inside <img> tags, so they animate on GitHub (which strips CSS/JS from markdown).
usage: python3 scripts/make_readme_assets.py
"""
import os
from xml.sax.saxutils import escape

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
os.makedirs(OUT, exist_ok=True)

BG0, BG1 = "#0d1117", "#161b33"
INK, INK2, MUTED = "#e6edf3", "#9da7b3", "#6e7681"
BLUE, ORANGE, AQUA, YELLOW, MAGENTA, GREEN = "#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b", "#3fb950"
RANK_COLORS = [BLUE, ORANGE, AQUA, YELLOW]
SANS = "font-family=\"'Segoe UI', Ubuntu, 'Helvetica Neue', Arial, sans-serif\""
MONO = "font-family=\"'JetBrains Mono', 'Fira Code', Menlo, Consolas, 'DejaVu Sans Mono', monospace\""


def nbsp(text):
    """Escape for XML and turn spaces into no-break spaces: renderers collapse
    runs of normal spaces in SVG text, which would wreck column alignment."""
    return escape(text).replace(" ", "\u00a0")


def write(name, svg):
    path = os.path.join(OUT, name)
    with open(path, "w") as f:
        f.write(svg)
    print("wrote", os.path.relpath(path))


# --------------------------------------------------------------------------- banner
def banner():
    W, H = 1200, 320
    cx, cy, R = 960, 160, 100
    nodes = [(cx, cy - R), (cx + R, cy), (cx, cy + R), (cx - R, cy)]
    parts = [f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img" aria-labelledby="t d">
<title id="t">Distributed Web Crawler</title>
<desc id="d">Animated banner: four MPI ranks, each running a team of OpenMP threads, exchange batches of URLs.</desc>
<defs>
  <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0" stop-color="{BG0}"/><stop offset="1" stop-color="{BG1}"/>
  </linearGradient>
  <linearGradient id="titleGrad" x1="0" y1="0" x2="1" y2="0">
    <stop offset="0" stop-color="{INK}"/><stop offset="0.55" stop-color="#9cc8ff"/><stop offset="1" stop-color="{AQUA}"/>
  </linearGradient>
  <pattern id="grid" width="32" height="32" patternUnits="userSpaceOnUse">
    <path d="M32 0H0V32" fill="none" stroke="#ffffff" stroke-opacity="0.04"/>
  </pattern>
  <radialGradient id="glow" cx="0.5" cy="0.5" r="0.5">
    <stop offset="0" stop-color="{BLUE}" stop-opacity="0.35"/><stop offset="1" stop-color="{BLUE}" stop-opacity="0"/>
  </radialGradient>
</defs>
<rect width="{W}" height="{H}" rx="18" fill="url(#bg)"/>
<rect width="{W}" height="{H}" rx="18" fill="url(#grid)"/>
<circle cx="{cx}" cy="{cy}" r="190" fill="url(#glow)">
  <animate attributeName="r" values="170;200;170" dur="6s" repeatCount="indefinite"/>
</circle>
''']
    # title block (slides in once, then stays)
    parts.append(f'''<g {SANS}>
  <g opacity="0">
    <animate attributeName="opacity" from="0" to="1" begin="0.1s" dur="0.9s" fill="freeze"/>
    <animateTransform attributeName="transform" type="translate" from="-30 0" to="0 0" begin="0.1s" dur="0.9s" fill="freeze"/>
    <text x="60" y="92" font-size="20" fill="{AQUA}" font-weight="600" letter-spacing="3">PDC SEMESTER PROJECT</text>
    <text x="58" y="152" font-size="54" font-weight="800" fill="url(#titleGrad)">Distributed Web Crawler</text>
  </g>
  <g opacity="0">
    <animate attributeName="opacity" from="0" to="1" begin="0.7s" dur="0.9s" fill="freeze"/>
    <text x="60" y="192" font-size="21" fill="{INK2}">Hybrid <tspan fill="{ORANGE}" font-weight="700">MPI</tspan> + <tspan fill="{BLUE}" font-weight="700">OpenMP</tspan> crawler in modern C++17</text>
  </g>
''')
    chips = [("12× speedup", BLUE), ("69 tests passing", GREEN), ("ASan + TSan clean", MAGENTA), ("robots.txt aware", YELLOW)]
    x = 60
    for i, (label, color) in enumerate(chips):
        w = 18 + len(label) * 8.6
        parts.append(f'''  <g opacity="0">
    <animate attributeName="opacity" from="0" to="1" begin="{1.2 + i * 0.2:.1f}s" dur="0.6s" fill="freeze"/>
    <rect x="{x}" y="222" width="{w:.0f}" height="32" rx="16" fill="{color}" fill-opacity="0.14" stroke="{color}" stroke-opacity="0.7"/>
    <text x="{x + w / 2:.0f}" y="243" font-size="14" font-weight="600" fill="{INK}" text-anchor="middle">{escape(label)}</text>
  </g>
''')
        x += w + 12
    parts.append("</g>\n")

    # links between every pair of ranks (Alltoallv is all-to-all)
    pairs = [(i, j) for i in range(4) for j in range(i + 1, 4)]
    for k, (i, j) in enumerate(pairs):
        (x1, y1), (x2, y2) = nodes[i], nodes[j]
        parts.append(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{INK2}" stroke-opacity="0.28" '
                     f'stroke-width="1.5" stroke-dasharray="4 6">'
                     f'<animate attributeName="stroke-dashoffset" from="0" to="-20" dur="{1.2 + k * 0.15:.2f}s" repeatCount="indefinite"/></line>\n')
    # URL packets travelling both ways along the links
    for k, (i, j) in enumerate(pairs):
        for direction in (0, 1):
            a, b = (i, j) if direction == 0 else (j, i)
            (x1, y1), (x2, y2) = nodes[a], nodes[b]
            dur = 2.2 + ((k * 7 + direction * 3) % 5) * 0.35
            begin = (k * 0.37 + direction * 1.1) % 2.5
            color = RANK_COLORS[a]
            parts.append(f'<circle r="4.5" fill="{color}"><animateMotion path="M{x1},{y1} L{x2},{y2}" dur="{dur:.2f}s" '
                         f'begin="{begin:.2f}s" repeatCount="indefinite"/>'
                         f'<animate attributeName="opacity" values="0;1;1;0" keyTimes="0;0.15;0.85;1" dur="{dur:.2f}s" '
                         f'begin="{begin:.2f}s" repeatCount="indefinite"/></circle>\n')
    # rank nodes with pulsing rings and "thread" bars
    for r, (x, y) in enumerate(nodes):
        c = RANK_COLORS[r]
        parts.append(f'''<g {SANS}>
  <circle cx="{x}" cy="{y}" r="36" fill="none" stroke="{c}" stroke-width="2">
    <animate attributeName="r" values="36;54" dur="2.4s" begin="{r * 0.6:.1f}s" repeatCount="indefinite"/>
    <animate attributeName="stroke-opacity" values="0.7;0" dur="2.4s" begin="{r * 0.6:.1f}s" repeatCount="indefinite"/>
  </circle>
  <circle cx="{x}" cy="{y}" r="36" fill="{BG0}" stroke="{c}" stroke-width="2.5"/>
  <text x="{x}" y="{y - 9}" font-size="13" font-weight="700" fill="{INK}" text-anchor="middle">rank {r}</text>
''')
        for t in range(4):  # 4 OpenMP threads
            bx = x - 17 + t * 9
            dur = 0.9 + ((r * 4 + t) % 5) * 0.17
            parts.append(f'  <rect x="{bx}" y="{y + 2}" width="6" height="14" rx="2" fill="{c}">'
                         f'<animate attributeName="height" values="4;16;7;14;4" dur="{dur:.2f}s" repeatCount="indefinite"/>'
                         f'<animate attributeName="y" values="{y + 16};{y + 4};{y + 13};{y + 6};{y + 16}" dur="{dur:.2f}s" repeatCount="indefinite"/></rect>\n')
        parts.append("</g>\n")
    parts.append(f'<rect x="{cx - 40}" y="{cy - 12}" width="80" height="22" rx="11" fill="{BG0}" stroke="{INK2}" stroke-opacity="0.4"/>\n')
    parts.append(f'<text x="{cx}" y="{cy + 4}" font-size="12" fill="{INK2}" text-anchor="middle" {MONO}>Alltoallv</text>\n')
    parts.append("</svg>\n")
    write("banner.svg", "".join(parts))


# --------------------------------------------------------------------------- pipeline
def pipeline():
    W, H = 1000, 250
    T = 6.0  # one round
    boxes = [
        ("① MPI_Allreduce", "global termination check", "sum(pending) == 0 ?", ORANGE),
        ("② OpenMP crawl", "fetch → parse → route", "T threads · shared frontier", BLUE),
        ("③ MPI_Alltoallv", "exchange URL batches", "owners dedup + enqueue", AQUA),
    ]
    bw, bh, gap, top = 260, 110, 60, 40
    x0 = (W - (3 * bw + 2 * gap)) / 2
    parts = [f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img" aria-labelledby="t d">
<title id="t">One BSP round</title>
<desc id="d">Each round every rank runs an Allreduce termination check, a local OpenMP crawl, then an Alltoallv exchange of URL batches, and repeats.</desc>
<defs><marker id="arr" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
  <path d="M0,0 L10,5 L0,10 z" fill="{INK2}"/></marker></defs>
<rect width="{W}" height="{H}" rx="16" fill="{BG0}"/>
''']
    centers = []
    for i, (title, l1, l2, c) in enumerate(boxes):
        x = x0 + i * (bw + gap)
        centers.append((x + bw / 2, top + bh / 2))
        a, b = i / 3, (i + 1) / 3
        # highlight active stage: glow during its third of the cycle
        kt = f"0;{a:.3f};{a + 0.01:.3f};{b - 0.01:.3f};{b:.3f};1"
        parts.append(f'''<g {SANS}>
  <rect x="{x}" y="{top}" width="{bw}" height="{bh}" rx="14" fill="{c}" fill-opacity="0.08" stroke="{c}" stroke-opacity="0.45" stroke-width="2"/>
  <rect x="{x}" y="{top}" width="{bw}" height="{bh}" rx="14" fill="{c}" fill-opacity="0.22" stroke="{c}" stroke-width="3" opacity="0">
    <animate attributeName="opacity" values="0;0;1;1;0;0" keyTimes="{kt}" dur="{T}s" repeatCount="indefinite"/>
  </rect>
  <text x="{x + bw / 2}" y="{top + 38}" font-size="19" font-weight="700" fill="{INK}" text-anchor="middle">{escape(title)}</text>
  <text x="{x + bw / 2}" y="{top + 66}" font-size="15" fill="{INK2}" text-anchor="middle">{escape(l1)}</text>
  <text x="{x + bw / 2}" y="{top + 90}" font-size="13" fill="{MUTED}" text-anchor="middle" {MONO}>{escape(l2)}</text>
</g>
''')
    for i in range(2):
        xa = x0 + i * (bw + gap) + bw + 6
        parts.append(f'<line x1="{xa}" y1="{top + bh / 2}" x2="{xa + gap - 12}" y2="{top + bh / 2}" stroke="{INK2}" stroke-width="2" marker-end="url(#arr)"/>\n')
    # return path: from the bottom of box 3 back to box 1 ("next round")
    yb = top + bh
    x1c, x3c = centers[0][0], centers[2][0]
    back = f"M{x3c},{yb + 4} C{x3c},{yb + 70} {x1c},{yb + 70} {x1c},{yb + 8}"
    parts.append(f'<path d="{back}" fill="none" stroke="{INK2}" stroke-width="2" stroke-dasharray="6 6" marker-end="url(#arr)">'
                 f'<animate attributeName="stroke-dashoffset" from="0" to="-24" dur="1s" repeatCount="indefinite"/></path>\n')
    parts.append(f'<text x="{(x1c + x3c) / 2}" y="{yb + 72}" font-size="14" fill="{INK2}" text-anchor="middle" {SANS}>'
                 f'next round … until no URL is pending anywhere</text>\n')
    # a token travelling through the loop
    loop = (f"M{x1c},{top + bh / 2} L{x3c},{top + bh / 2} L{x3c},{yb + 4} "
            f"C{x3c},{yb + 70} {x1c},{yb + 70} {x1c},{yb + 8} Z")
    parts.append(f'<circle r="7" fill="{YELLOW}" stroke="{BG0}" stroke-width="2">'
                 f'<animateMotion path="{loop}" dur="{T}s" repeatCount="indefinite" keyPoints="0;0.62;1" keyTimes="0;0.66;1" calcMode="linear"/></circle>\n')
    parts.append("</svg>\n")
    write("pipeline.svg", "".join(parts))


# --------------------------------------------------------------------------- terminal
def terminal():
    # (kind, text, extra-colour) - output captured from a real run of the commands
    lines = [
        ("cmd", "module load mpi/openmpi-x86_64"),
        ("cmd", "cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j"),
        ("out", "[100%] Built target crawler"),
        ("cmd", "python3 tools/gen_site.py --pages 600 --domains 8 --out site"),
        ("out", "generated 600 pages on 8 domains in 'site' (domain sizes min/max = 75/75, 5399 content links)"),
        ("cmd", "python3 tools/serve.py --site site &"),
        ("out", "serving 8 domains on ports 8001-8008 with latency 50.0-200.0 ms"),
        ("cmd", "mpirun -np 4 ./build/crawler --mode hybrid --threads 8 --max-depth 100 \\"),
        ("cont", "      --seed http://127.0.0.1:8001/page0.html"),
        ("head", "=== Crawl summary: mode=hybrid ranks=4 threads/rank=8 ==="),
        ("dim", "rank    pages       ok  errors  robots      sent      recv    busy_s    idle_s    sync_s"),
        ("out", "   0      250      225       7       2       296       271     34.58      2.30      4.28"),
        ("out", "   1      336      300      11       2       260       339     44.43      2.97      2.97"),
        ("out", "   2       83       75       3       0       159       105     13.22      1.39      7.07"),
        ("out", "   3        0        0       0       0         0         0      0.00      0.01      8.89"),
        ("good", "total: 669 pages (600 ok) in 8.899 s = 75.2 pages/s | 1.45 MB downloaded"),
        ("good2", "comm : 715 URLs in 11 batches (29.2 KB) over 3 rounds | load imbalance (max/mean) 2.009"),
    ]
    lh, fs, cw = 21, 13, 7.85          # line height, font size, approx monospace char width
    W = 980
    H = 70 + lh * len(lines) + 30
    T = 24.0                            # full loop duration (s)
    hold_end = 0.96                     # fraction where everything fades out
    t = 0.6
    sched = []
    for kind, text in lines:
        if kind in ("cmd", "cont"):
            dur = min(2.2, 0.35 + len(text) * 0.028)
            sched.append((t, t + dur))
            t += dur + (0.25 if kind == "cmd" else 0.15)
            if kind == "cmd" and text.startswith("mpirun"):
                pass
        else:
            pause = 1.6 if kind == "head" else 0.12
            t += pause if kind == "head" else 0
            sched.append((t, t))
            t += 0.12 if kind != "head" else 0.3
    assert t / T < hold_end, f"animation too long: {t:.1f}s"
    colors = {"out": INK2, "dim": MUTED, "head": AQUA, "good": GREEN, "good2": YELLOW, "cont": INK}

    parts = [f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img" aria-labelledby="t d">
<title id="t">Running the crawler</title>
<desc id="d">A terminal builds the project, generates and serves a synthetic site, then runs a hybrid MPI and OpenMP crawl with 4 ranks and 8 threads; it crawls 600 pages.</desc>
<rect width="{W}" height="{H}" rx="12" fill="{BG0}" stroke="#30363d"/>
<rect width="{W}" height="36" rx="12" fill="#161b22"/><rect y="24" width="{W}" height="12" fill="#161b22"/>
<circle cx="22" cy="18" r="6" fill="#ff5f57"/><circle cx="42" cy="18" r="6" fill="#febc2e"/><circle cx="62" cy="18" r="6" fill="#28c840"/>
<text x="{W / 2}" y="23" font-size="13" fill="{MUTED}" text-anchor="middle" {SANS}>bash — distributed-crawler</text>
<g {MONO} font-size="{fs}">
''']
    fade = f'<animate attributeName="opacity" values="1;1;0" keyTimes="0;{hold_end};1" dur="{T}s" repeatCount="indefinite"/>'
    parts.append(f'<g>{fade}\n')
    for i, ((kind, text), (a, b)) in enumerate(zip(lines, sched)):
        y = 62 + i * lh
        ka, kb = a / T, b / T
        if kind in ("cmd", "cont"):
            prefix = "$ " if kind == "cmd" else ""
            full = len(prefix + text) * cw + 6
            parts.append(f'<clipPath id="c{i}"><rect x="18" y="{y - fs - 2}" height="{lh}" width="0">'
                         f'<animate attributeName="width" values="0;0;{full:.0f};{full:.0f}" keyTimes="0;{ka:.4f};{kb:.4f};1" '
                         f'dur="{T}s" repeatCount="indefinite"/></rect></clipPath>\n')
            p = f'<tspan fill="{GREEN}" font-weight="700">$ </tspan>' if kind == "cmd" else ""
            parts.append(f'<text x="20" y="{y}" fill="{INK}" clip-path="url(#c{i})">{p}{nbsp(text)}</text>\n')
        else:
            weight = ' font-weight="700"' if kind in ("head", "good", "good2") else ""
            parts.append(f'<text x="20" y="{y}" fill="{colors[kind]}"{weight} opacity="0">{nbsp(text)}'
                         f'<animate attributeName="opacity" values="0;0;1;1" keyTimes="0;{ka:.4f};{min(ka + 0.004, 0.999):.4f};1" '
                         f'dur="{T}s" repeatCount="indefinite"/></text>\n')
    # final prompt with blinking cursor
    y = 62 + len(lines) * lh
    kf = (t + 0.3) / T
    parts.append(f'<g opacity="0"><animate attributeName="opacity" values="0;0;1;1" keyTimes="0;{kf:.4f};{kf + 0.004:.4f};1" dur="{T}s" repeatCount="indefinite"/>'
                 f'<text x="20" y="{y}" fill="{GREEN}" font-weight="700">$ </text>'
                 f'<rect x="{20 + 2 * cw:.0f}" y="{y - fs + 1}" width="8" height="{fs + 2}" fill="{INK}">'
                 f'<animate attributeName="opacity" values="1;0;1" dur="1s" repeatCount="indefinite"/></rect></g>\n')
    parts.append("</g>\n</g>\n</svg>\n")
    write("terminal.svg", "".join(parts))


if __name__ == "__main__":
    banner()
    pipeline()
    terminal()
