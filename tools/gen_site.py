#!/usr/bin/env python3
"""Generate a synthetic multi-domain website as static HTML files.

Each "domain" is served by tools/serve.py on its own localhost port
(127.0.0.1:BASE_PORT+k), so the crawler sees D distinct domains.

Graph construction (deterministic for a given --seed):
  * pages 0..N-1 are assigned to domains; with --skew > 0 domain sizes follow
    a Zipf-like distribution (domain 0 is the biggest) to study load imbalance.
  * reachability: page i > 0 is linked from page (i-1)//2 (binary tree), so the
    whole site is reachable from page 0 regardless of the random links.
  * each page has --links extra links; with probability --intra a link points
    to a page of the same domain (real sites are mostly self-linked), otherwise
    to a random page anywhere.
  * extras for robustness testing: links into /private/ (blocked by robots.txt),
    to a .pdf (non-HTML), to missing pages (404), relative/fragment/mailto links
    and /old<i>.html URLs that the server 301-redirects to /page<i>.html.

Outputs <out>/manifest.json describing ports, seeds and expected page counts.
"""
import argparse
import json
import os
import random
import shutil

FILLER = ("Parallel and distributed computing lets many processors cooperate on one "
          "problem. Web crawling is embarrassingly parallel across pages but needs "
          "coordination for deduplication, politeness and termination. ").split()


def zipf_weights(n, s):
    return [1.0 / ((k + 1) ** s) for k in range(n)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pages", type=int, default=1000)
    ap.add_argument("--domains", type=int, default=8)
    ap.add_argument("--links", type=int, default=8, help="random links per page")
    ap.add_argument("--intra", type=float, default=0.7, help="probability a link stays on the same domain")
    ap.add_argument("--skew", type=float, default=0.0, help="Zipf exponent for domain sizes (0 = uniform)")
    ap.add_argument("--base-port", type=int, default=8001)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--words", type=int, default=150, help="filler words per page (page size)")
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--out", default="site")
    a = ap.parse_args()

    rng = random.Random(a.seed)
    if a.domains < 1 or a.pages < a.domains:
        raise SystemExit("need pages >= domains >= 1")

    # --- assign pages to domains (page 0 -> domain 0; every domain gets >= 1 page)
    weights = zipf_weights(a.domains, a.skew)
    domain_of = [0] * a.pages
    for i in range(1, a.pages):
        domain_of[i] = i % a.domains if (a.skew == 0 or i < a.domains) else \
            rng.choices(range(a.domains), weights)[0]
    pages_by_domain = [[] for _ in range(a.domains)]
    for i, d in enumerate(domain_of):
        pages_by_domain[d].append(i)

    def origin(d):
        return f"http://{a.host}:{a.base_port + d}"

    def url(i):
        return f"{origin(domain_of[i])}/page{i}.html"

    # --- write files
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    for d in range(a.domains):
        os.makedirs(os.path.join(a.out, f"d{d}", "private"), exist_ok=True)
        with open(os.path.join(a.out, f"d{d}", "robots.txt"), "w") as f:
            f.write("User-agent: *\nDisallow: /private/\n")
        with open(os.path.join(a.out, f"d{d}", "private", "secret.html"), "w") as f:
            f.write("<html><body>You should not be here.</body></html>")
        with open(os.path.join(a.out, f"d{d}", "report.pdf"), "wb") as f:
            f.write(b"%PDF-1.4\n" + bytes(rng.getrandbits(8) for _ in range(2048)))

    edges = 0
    for i in range(a.pages):
        d = domain_of[i]
        targets = []
        for c in (2 * i + 1, 2 * i + 2):            # binary-tree children => reachability
            if c < a.pages:
                targets.append(url(c))
        for _ in range(a.links):
            if rng.random() < a.intra:
                targets.append(url(rng.choice(pages_by_domain[d])))
            else:
                targets.append(url(rng.randrange(a.pages)))
        extras = []
        if i % 10 == 0:
            extras.append("/private/secret.html")   # robots.txt blocked
        if i % 13 == 0:
            extras.append("report.pdf")             # non-HTML (relative link)
        if i % 29 == 0:
            extras.append(f"/missing{i}.html")      # 404
        if i % 17 == 0 and a.pages > 1:
            extras.append(f"/old{pages_by_domain[d][i % len(pages_by_domain[d])]}.html")  # 301
        extras += ["#top", f"mailto:webmaster@site{d}.test", "javascript:void(0)"]
        edges += len(targets)

        words = " ".join(rng.choice(FILLER) for _ in range(a.words))
        links_html = "\n".join(f'    <li><a href="{t}">{t.rsplit("/", 1)[-1]}</a></li>'
                               for t in targets + extras)
        html = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
  <title>Site {d} - Page {i}</title></head>
<body>
  <h1 id="top">Site {d} &middot; Page {i}</h1>
  <p>{words}</p>
  <ul>
{links_html}
  </ul>
</body></html>
"""
        with open(os.path.join(a.out, f"d{d}", f"page{i}.html"), "w") as f:
            f.write(html)

    sizes = [len(p) for p in pages_by_domain]
    manifest = {
        "host": a.host,
        "base_port": a.base_port,
        "domains": [{"index": d, "port": a.base_port + d, "dir": f"d{d}", "pages": sizes[d]}
                    for d in range(a.domains)],
        "pages": a.pages,
        "edges": edges,
        "seed_urls": [url(0)],
        "allowed_domains": [f"{a.host}:{a.base_port + d}" for d in range(a.domains)],
        # Every page is reachable; additionally each domain hosts /private/ (blocked),
        # /report.pdf (non-HTML) and dangling /missing*.html links.
        "expected_html_pages": a.pages,
        "params": vars(a),
    }
    with open(os.path.join(a.out, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=2)
    print(f"generated {a.pages} pages on {a.domains} domains in '{a.out}' "
          f"(domain sizes min/max = {min(sizes)}/{max(sizes)}, {edges} content links)")
    print(f"seed: {url(0)}")


if __name__ == "__main__":
    main()
