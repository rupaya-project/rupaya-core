#!/usr/bin/env python3
"""Make or check a BitTorrent v1 .torrent for a release directory, SPEC.md or a chain bundle
(T119, FR-032). No dependencies, no tracker needed: clients find peers through the DHT from the
magnet link alone.

  make_torrent.py make <file or dir> <out.torrent> [--tracker URL]... [--webseed URL]...
  make_torrent.py verify <file.torrent> <file or dir>     exit 0 only if every piece matches
"""
import hashlib
import os
import sys

PIECE = 256 * 1024


def bencode(x):
    if isinstance(x, int):
        return b"i%de" % x
    if isinstance(x, (bytes, str)):
        b = x.encode() if isinstance(x, str) else x
        return b"%d:" % len(b) + b
    if isinstance(x, list):
        return b"l" + b"".join(bencode(v) for v in x) + b"e"
    if isinstance(x, dict):
        keys = sorted(x, key=lambda k: k.encode() if isinstance(k, str) else k)
        return b"d" + b"".join(bencode(k) + bencode(x[k]) for k in keys) + b"e"
    raise TypeError(type(x))


def bdecode(b, i=0):
    c = b[i:i + 1]
    if c == b"i":
        j = b.index(b"e", i)
        return int(b[i + 1:j]), j + 1
    if c == b"l" or c == b"d":
        i += 1
        items = []
        while b[i:i + 1] != b"e":
            v, i = bdecode(b, i)
            items.append(v)
        if c == b"l":
            return items, i + 1
        return {items[k].decode(): items[k + 1] for k in range(0, len(items), 2)}, i + 1
    j = b.index(b":", i)
    n = int(b[i:j])
    return b[j + 1:j + 1 + n], j + 1 + n


def files_of(root):
    if os.path.isfile(root):
        return [(os.path.basename(root), root)]
    out = []
    for d, _, names in os.walk(root):
        for n in names:
            full = os.path.join(d, n)
            out.append((os.path.relpath(full, root), full))
    return sorted(out)


def pieces(paths):
    h, buf, out = hashlib.sha1, b"", []
    for p in paths:
        with open(p, "rb") as f:
            while True:
                chunk = f.read(PIECE - len(buf))
                if not chunk:
                    break
                buf += chunk
                if len(buf) == PIECE:
                    out.append(h(buf).digest())
                    buf = b""
    if buf:
        out.append(h(buf).digest())
    return b"".join(out)


def info_for(root):
    fs = files_of(root)
    info = {"name": os.path.basename(os.path.normpath(root)), "piece length": PIECE,
            "pieces": pieces([full for _, full in fs])}
    if os.path.isfile(root):
        info["length"] = os.path.getsize(root)
    else:
        info["files"] = [{"length": os.path.getsize(full), "path": rel.split(os.sep)} for rel, full in fs]
    return info


def main(argv):
    if len(argv) >= 3 and argv[0] == "make":
        root, out = argv[1], argv[2]
        trackers = [argv[i + 1] for i in range(3, len(argv) - 1) if argv[i] == "--tracker"]
        seeds = [argv[i + 1] for i in range(3, len(argv) - 1) if argv[i] == "--webseed"]
        t = {"info": info_for(root), "created by": "rupaya make_torrent.py"}
        if trackers:
            t["announce"] = trackers[0]
            t["announce-list"] = [[u] for u in trackers]
        if seeds:
            t["url-list"] = seeds
        with open(out, "wb") as f:
            f.write(bencode(t))
        ih = hashlib.sha1(bencode(t["info"])).hexdigest()
        magnet = f"magnet:?xt=urn:btih:{ih}&dn={t['info']['name']}" + "".join(f"&tr={u}" for u in trackers)
        print(magnet)
        return 0
    if len(argv) == 3 and argv[0] == "verify":
        with open(argv[1], "rb") as f:
            t, _ = bdecode(f.read())
        want = t["info"]
        have = info_for(argv[2])
        have["name"] = want["name"]  # a renamed folder is fine; its contents must be identical
        ok = bencode(have) == bencode(want)  # canonical encodings: equal info-hash, every piece
        print("OK: every piece matches" if ok else "FAIL: content differs from the torrent")
        return 0 if ok else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
