#!/usr/bin/env python3
"""Fill data/testnet.json (and, with --explorer, data/explorer.json) from a running node.

    python3 tools/snapshot.py --source "a volunteer node in <place>"            # testnet
    python3 tools/snapshot.py --explorer --blocks 10 --source "..."            # and recent blocks
    python3 tools/snapshot.py --cli /path/to/rupx-cli --net regtest --dry-run  # print, write nothing

It only asks the node read-only questions (getinfo, getpeerinfo, getblockhash, getblock) and decodes
the raw blocks itself (SPEC.md §2, §4), checking each block hash.
The result is one node's view at one moment, and the site says so next to it.
"""
import argparse
import datetime as dt
import hashlib
import json
import shlex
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


def tagged_hash(tag, m):
    """SPEC.md §1.4: SHA256(SHA256(tag) || SHA256(tag) || m)."""
    t = hashlib.sha256(tag.encode()).digest()
    return hashlib.sha256(t + t + m).digest()


_CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"


def _polymod(values):
    chk = 1
    for v in values:
        top = chk >> 25
        chk = (chk & 0x1FFFFFF) << 5 ^ v
        for i, g in enumerate((0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3)):
            if (top >> i) & 1:
                chk ^= g
    return chk


def bech32m(hrp, data):
    """BIP350 bech32m encode of raw bytes (SPEC.md §7.4; same as lib/rupx-crypto/bech32m.c)."""
    d5, acc, bits = [], 0, 0
    for byte in data:
        acc = (acc << 8) | byte
        bits += 8
        while bits >= 5:
            bits -= 5
            d5.append((acc >> bits) & 31)
    if bits:
        d5.append((acc << (5 - bits)) & 31)
    pre = [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp]
    chk = _polymod(pre + d5 + [0] * 6) ^ 0x2BC830A3
    return hrp + "1" + "".join(_CHARSET[x] for x in d5 + [(chk >> 5 * (5 - i)) & 31 for i in range(6)])


HRP = {"mainnet": "rupx", "testnet": "trupx", "regtest": "rrupx"}
OUT_TYPES = {0: "key", 1: "script", 2: "data", 3: "post-quantum"}  # §2.1: PAY_KEY, PAY_SCRIPT, NULL_DATA, PAY_PQ


def parse_tx(b, i, hrp):
    """One transaction at b[i:] (SPEC.md §2.1). Returns (dict, next index). Witnesses are skipped, not stored."""
    start = i

    def take(n):
        nonlocal i
        if i + n > len(b):
            raise ValueError("TRUNCATED")
        i += n
        return b[i - n:i]

    _, i = read_varint(b, i)  # version
    n_in, i = read_varint(b, i)
    if not 1 <= n_in <= 2500:
        raise ValueError("TOO_MANY")
    ins = []
    for _ in range(n_in):
        prev = take(32)
        idx, i = read_varint(b, i)
        _, i = read_varint(b, i)  # sequence
        ins.append((prev, idx))
    n_out, i = read_varint(b, i)
    if not 1 <= n_out <= 2500:
        raise ValueError("TOO_MANY")
    outs = []
    for _ in range(n_out):
        amount, i = read_varint(b, i)
        typ = take(1)[0]
        if typ == 2:
            n, i = read_varint(b, i)
            payload = take(n)
        elif typ in (0, 1, 3):
            payload = take(32)
        else:
            raise ValueError("OUTPUT_TYPE")
        o = {"amount": amount, "type": OUT_TYPES[typ]}
        if typ == 2:
            o["data"] = payload.hex()
        else:
            o["address"] = bech32m(hrp, bytes([{0: 1, 1: 2, 3: 3}[typ]]) + payload)  # §7.4 versions 1, 2, 3
        outs.append(o)
    _, i = read_varint(b, i)  # locktime
    base_end = i
    for _ in range(n_in):
        n_items, i = read_varint(b, i)
        for _ in range(n_items):
            n, i = read_varint(b, i)
            take(n)
    coinbase = ins[0][0] == bytes(32)
    tx = {"txid": tagged_hash("RUPX/tx", b[start:base_end]).hex(), "size": i - start, "coinbase": coinbase,
          "inputs": [] if coinbase else [{"txid": p.hex(), "index": x} for p, x in ins], "outputs": outs}
    return tx, i


def parse_block(hex_block, hrp):
    """Header fields and every transaction of a serialized block (§4.1, §4.3)."""
    b = bytes.fromhex(hex_block)
    s = block_summary(hex_block)
    i = HEADER_LEN
    if s["pow_type"] == 1:
        n, i = read_varint(b, i)
        i += n
    n_tx, i = read_varint(b, i)
    txs = []
    for _ in range(n_tx):
        tx, i = parse_tx(b, i, hrp)
        txs.append(tx)
    if i != len(b):
        raise ValueError("TRAILING_DATA")
    return {**s, "hash": tagged_hash("RUPX/block", b[:88]).hex(), "prev": b[4:36].hex(), "transactions": txs}


def add_fees(blocks):
    """Fee = inputs - outputs, only where every spent output sits in a block of this snapshot; else None."""
    coins = {(t["txid"], n): o["amount"] for blk in blocks for t in blk["transactions"] for n, o in enumerate(t["outputs"])}
    for blk in blocks:
        for t in blk["transactions"]:
            if t["coinbase"]:
                t["fee"] = None
                continue
            got = [coins.get((i["txid"], i["index"])) for i in t["inputs"]]
            t["fee"] = None if None in got else sum(got) - sum(o["amount"] for o in t["outputs"])


def rpc(cli, net, *args, datadir=None):
    cmd = shlex.split(cli) + ([f"-{net}"] if net != "mainnet" else []) + ([f"-datadir={datadir}"] if datadir else []) + list(args)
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
    ap.add_argument("--out", help="write the JSON files into this folder instead of data/ (the live feed)")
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
            blk = parse_block(rpc(a.cli, a.net, "getblock", bh, datadir=a.datadir), HRP[a.net])
            if blk.pop("hash") != bh:
                raise SystemExit(f"block {h}: hash computed from the bytes differs from the node's; refusing to publish")
            blocks.append({"height": h, "hash": bh, "prev": blk["prev"], "time": iso(blk["timestamp"]), "timestamp": blk["timestamp"],
                           "pow_type": blk["pow_type"], "size": blk["size"], "txs": blk["txs"], "transactions": blk["transactions"]})
        add_fees(blocks)
        out["explorer.json"] = {"snapshot": {"network": a.net, "time": now, "source": a.source, "blocks": blocks}}

    for name, data in out.items():
        if a.out:  # live feed: no _doc, and replaced in one step so a reader never sees half a file
            path = Path(a.out) / name
        else:
            path = SITE / "data" / name
            data = {"_doc": json.loads(path.read_text(encoding="utf-8")).get("_doc", ""), **data}
        text = json.dumps(data, indent=2, ensure_ascii=False) + "\n"
        if a.dry_run:
            print(f"--- {path}\n{text}")
        else:
            tmp = path.with_suffix(".tmp")
            tmp.write_text(text, encoding="utf-8")
            tmp.replace(path)
            print(f"wrote {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
