#!/usr/bin/env python3
"""Fill data/testnet.json (and, with --explorer, data/explorer.json) from a running node.

    python3 tools/snapshot.py --source "a volunteer node in <place>"            # testnet
    python3 tools/snapshot.py --explorer --blocks 10 --source "..."            # and recent blocks
    python3 tools/snapshot.py --cli /path/to/rupx-cli --net regtest --dry-run  # print, write nothing

It only asks the node read-only questions (getinfo, getpeerinfo, getblockhash, getblock).
The result is one node's view at one moment, and the site says so next to it.
"""
import argparse
import datetime as dt
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

SITE = Path(__file__).resolve().parent.parent
HEADER_LEN = 89  # SPEC.md §4.1: version u32, prev [32], merkle [32], timestamp u64, target u32, nonce u64, pow_type u8


def read_varint(b, i):
    """SPEC.md §1.2 unsigned LEB128. Returns (value, next index)."""
    value, shift = 0, 0
    for n in range(10):
        if i >= len(b):
            raise ValueError("TRUNCATED")
        byte = b[i]
        i += 1
        value |= (byte & 0x7F) << shift
        if not byte & 0x80:
            if n and byte == 0:
                raise ValueError("NONMINIMAL")
            if value >= 1 << 64:
                raise ValueError("OVERFLOW")
            return value, i
        shift += 7
    raise ValueError("OVERFLOW")


def block_summary(hex_block):
    """Timestamp, proof-of-work type and transaction count from a serialized block (§4.1, §4.3)."""
    b = bytes.fromhex(hex_block)
    if len(b) < HEADER_LEN + 1:
        raise ValueError("block too short")
    (timestamp,) = struct.unpack_from("<Q", b, 68)
    pow_type = b[88]
    i = HEADER_LEN
    if pow_type == 1:
        n, i = read_varint(b, i)  # auxpow is `bytes`: varint length, then data
        i += n
    n_tx, _ = read_varint(b, i)
    return {"timestamp": timestamp, "pow_type": pow_type, "txs": n_tx, "size": len(b)}


def rpc(cli, net, *args, datadir=None):
    cmd = [cli] + ([f"-{net}"] if net != "mainnet" else []) + ([f"-datadir={datadir}"] if datadir else []) + list(args)
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if out.returncode != 0:
        raise SystemExit(f"{' '.join(cmd)} failed: {out.stderr.strip() or out.stdout.strip()}")
    reply = json.loads(out.stdout)
    if isinstance(reply, dict) and "error" in reply:
        raise SystemExit(f"{args[0]}: node replied {reply['error']}")
    return reply["result"] if isinstance(reply, dict) and "result" in reply else reply


def iso(ts):
    return dt.datetime.fromtimestamp(ts, dt.timezone.utc).strftime("%Y-%m-%d %H:%M UTC")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cli", default=shutil.which("rupx-cli") or "rupx-cli")
    ap.add_argument("--datadir", help="the node's data folder, if not the default")
    ap.add_argument("--net", default="testnet", choices=["testnet", "mainnet", "regtest"])
    ap.add_argument("--source", required=True, help="who runs the node, in a few words; shown on the site")
    ap.add_argument("--explorer", action="store_true", help="also write recent blocks to data/explorer.json")
    ap.add_argument("--blocks", type=int, default=10)
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args(argv)

    info = rpc(a.cli, a.net, "getinfo", datadir=a.datadir)
    peers = rpc(a.cli, a.net, "getpeerinfo", datadir=a.datadir)
    now = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
    snap = {"height": info["height"], "peers": sum(1 for p in peers if p.get("ready")),
            "tip": info["tip"], "time": now, "source": a.source}
    out = {"testnet.json": {"snapshot": snap}} if a.net != "mainnet" else {}

    if a.explorer:
        blocks = []
        for h in range(info["height"], max(-1, info["height"] - a.blocks), -1):
            bh = rpc(a.cli, a.net, "getblockhash", str(h), datadir=a.datadir)
            s = block_summary(rpc(a.cli, a.net, "getblock", bh, datadir=a.datadir))
            blocks.append({"height": h, "hash": bh, "time": iso(s["timestamp"]), "txs": s["txs"]})
        out["explorer.json"] = {"snapshot": {"network": a.net, "time": now, "source": a.source, "blocks": blocks}}

    for name, data in out.items():
        path = SITE / "data" / name
        old = json.loads(path.read_text(encoding="utf-8"))
        data = {"_doc": old.get("_doc", ""), **data}
        text = json.dumps(data, indent=2, ensure_ascii=False) + "\n"
        if a.dry_run:
            print(f"--- {path}\n{text}")
        else:
            path.write_text(text, encoding="utf-8")
            print(f"wrote {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
