#!/usr/bin/env python3
"""Serve the explorer's live feed: the files snapshot.py --out writes, and nothing else.

    python3 -I tools/feed_server.py /var/lib/rupx-feed 127.0.0.1:8787

It binds to localhost only; a Cloudflare Tunnel publishes it as testnet.rupaya.io. Read-only, GET only.
"""
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

FILES = ("explorer.json", "testnet.json")


def handler(root):
    class Feed(BaseHTTPRequestHandler):
        def do_GET(self):
            name = self.path.split("?", 1)[0].lstrip("/")
            body = (root / name).read_bytes() if name in FILES and (root / name).is_file() else None
            self.send_response(200 if body is not None else 404)
            self.send_header("Content-Type", "application/json; charset=utf-8" if body is not None else "text/plain")
            self.send_header("Access-Control-Allow-Origin", "*")  # public chain data; the site lives on another host
            self.send_header("Cache-Control", "public, max-age=20")
            self.send_header("X-Content-Type-Options", "nosniff")
            body = body if body is not None else b"not found\n"
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *a):  # no visitor IPs in the logs
            pass

    return Feed


if __name__ == "__main__":
    root, addr = Path(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1:8787"
    host, port = addr.rsplit(":", 1)
    ThreadingHTTPServer((host, int(port)), handler(root)).serve_forever()
