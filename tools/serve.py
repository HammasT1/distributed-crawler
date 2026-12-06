#!/usr/bin/env python3
"""Serve a site produced by gen_site.py: one HTTP server per fake domain.

Each domain k listens on 127.0.0.1:(base_port+k) and serves <site>/d<k>/.
Every request sleeps a random time in [--latency-min, --latency-max] ms to
simulate network round-trip + server time, which is what makes crawling
I/O-bound and therefore worth parallelising.

Special paths:
  /old<i>.html  -> 301 redirect to /page<i>.html
  /slow.html    -> sleeps --slow-seconds before answering (timeout testing)
  /redirect-loop.html -> redirects to itself (redirect-limit testing)

Usage:  python3 tools/serve.py --site site --latency-min 50 --latency-max 200
Stop with Ctrl-C.
"""
import argparse
import json
import os
import random
import re
import signal
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CTYPES = {".html": "text/html; charset=utf-8", ".txt": "text/plain", ".pdf": "application/pdf"}


def make_handler(root, args, stats):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"   # keep-alive: lets libcurl reuse connections
        server_version = "PDCTestServer/1.0"
        # Headers and body are written separately; with Nagle enabled the second
        # small write waits for the client's delayed ACK (~40 ms) -> fake latency.
        disable_nagle_algorithm = True

        def log_message(self, fmt, *a):  # silence default per-request logging
            pass

        def _send(self, code, body=b"", ctype="text/html; charset=utf-8", headers=None):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            for k, v in (headers or {}).items():
                self.send_header(k, v)
            self.end_headers()
            if self.command != "HEAD":
                self.wfile.write(body)

        def do_HEAD(self):
            self.do_GET()

        def do_GET(self):
            with stats["lock"]:
                stats["requests"] += 1
            if args.latency_max > 0:
                time.sleep(random.uniform(args.latency_min, args.latency_max) / 1000.0)
            path = self.path.split("?", 1)[0].split("#", 1)[0]

            m = re.fullmatch(r"/old(\d+)\.html", path)
            if m:
                return self._send(301, b"", headers={"Location": f"/page{m.group(1)}.html"})
            if path == "/redirect-loop.html":
                return self._send(302, b"", headers={"Location": "/redirect-loop.html"})
            if path == "/slow.html":
                time.sleep(args.slow_seconds)
                return self._send(200, b"<html><body>slow</body></html>")

            rel = os.path.normpath(path.lstrip("/")) if path != "/" else "page0.html"
            full = os.path.join(root, rel)
            if rel.startswith("..") or not os.path.isfile(full):
                return self._send(404, b"<html><body>404 Not Found</body></html>")
            with open(full, "rb") as f:
                body = f.read()
            self._send(200, body, CTYPES.get(os.path.splitext(full)[1], "application/octet-stream"))

    return Handler


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 256   # default (5) drops connections under a 32-thread crawl


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--site", default="site")
    ap.add_argument("--latency-min", type=float, default=50.0, help="ms")
    ap.add_argument("--latency-max", type=float, default=200.0, help="ms")
    ap.add_argument("--slow-seconds", type=float, default=30.0)
    args = ap.parse_args()

    with open(os.path.join(args.site, "manifest.json")) as f:
        manifest = json.load(f)

    stats = {"requests": 0, "lock": threading.Lock()}
    servers = []
    for d in manifest["domains"]:
        srv = Server((manifest["host"], d["port"]),
                     make_handler(os.path.join(args.site, d["dir"]), args, stats))
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        servers.append(srv)
    print(f"serving {len(servers)} domains on ports {manifest['domains'][0]['port']}-"
          f"{manifest['domains'][-1]['port']} with latency {args.latency_min}-{args.latency_max} ms",
          flush=True)
    print(f"seed: {manifest['seed_urls'][0]}", flush=True)

    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    signal.signal(signal.SIGINT, lambda *_: stop.set())
    stop.wait()
    for s in servers:
        s.shutdown()
    print(f"served {stats['requests']} requests", file=sys.stderr)


if __name__ == "__main__":
    main()
