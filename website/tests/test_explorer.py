"""Transaction and block decoding for the explorer, checked against the repo's own spec vectors, and the page."""
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
sys.path.insert(0, str(HERE.parent))
from snapshot import add_fees, bech32m, parse_block, parse_tx  # noqa: E402
from rupsite import pages  # noqa: E402

VEC = HERE.parent.parent / "tests" / "vectors"


def rows(name):
    return [[c.strip() for c in ln.split(" | ")] for ln in (VEC / name).read_text().splitlines() if ln and not ln.startswith("#")]


class Decode(unittest.TestCase):
    def test_every_valid_tx_vector_gives_the_spec_txid(self):
        n = 0
        for name, raw, want in rows("tx.hex"):
            if want.startswith("ERR"):
                continue
            tx, end = parse_tx(bytes.fromhex(raw), 0, "rupx")
            self.assertEqual(end, len(raw) // 2, name)
            self.assertEqual(tx["txid"], want[:64], name)
            n += 1
        self.assertEqual(n, 10)

    def test_output_kinds_and_addresses(self):
        by = {name: parse_tx(bytes.fromhex(raw), 0, "trupx")[0] for name, raw, want in rows("tx.hex") if not want.startswith("ERR")}
        self.assertEqual([o["type"] for o in by["pay_pq"]["outputs"]], ["post-quantum", "key"])
        self.assertTrue(by["pay_pq"]["outputs"][0]["address"].startswith("trupx1q"))
        self.assertIn("data", [o["type"] for o in by["null_data"]["outputs"]])
        self.assertTrue(by["coinbase"]["coinbase"] and by["coinbase"]["inputs"] == [])
        self.assertFalse(by["standard_1in_2out"]["coinbase"])
        self.assertEqual(by["max_amount"]["outputs"][0]["amount"], 10**16)

    def test_truncated_and_unknown_type_are_refused(self):
        bad = {n: raw for n, raw, want in rows("tx.hex") if want.startswith("ERR")}
        for name in ("truncated", "unknown_output_type", "no_inputs", "no_outputs"):
            with self.assertRaises(ValueError, msg=name):
                parse_tx(bytes.fromhex(bad[name]), 0, "rupx")

    def test_pq_address_matches_spec_vector(self):
        (_, key, want), = [r for r in rows("wallet_addrs.hex") if r[0] == "pq_key"]
        self.assertEqual(bech32m("rrupx", b"\x03" + bytes.fromhex(key)).encode().hex(), want[64:])

    def test_block_vectors_hash_and_tx_count(self):
        n = 0
        for name, raw, want in rows("block.hex"):
            if want.startswith("ERR") or name in ("pow_type_2", "no_txs", "trailing", "truncated_header"):
                continue
            blk = parse_block(raw, "rupx")
            self.assertEqual(blk["hash"], want, name)
            self.assertEqual(len(blk["transactions"]), blk["txs"], name)
            n += 1
        self.assertGreaterEqual(n, 4)

    def test_fees(self):
        def tx(txid, ins, outs, cb=False):
            return {"txid": txid, "coinbase": cb, "inputs": [{"txid": t, "index": i} for t, i in ins],
                    "outputs": [{"amount": a} for a in outs]}
        blocks = [{"transactions": [tx("b", [("a", 0)], [70, 20]), tx("c", [("zz", 0)], [5]), tx("m", [], [100], True)]},
                  {"transactions": [tx("a", [], [100], True)]}]
        add_fees(blocks)
        t = {x["txid"]: x["fee"] for b in blocks for x in b["transactions"]}
        self.assertEqual(t, {"b": 10, "c": None, "m": None, "a": None})


class Page(unittest.TestCase):
    def render(self, snap):
        return pages.explorer({"data": {"explorer": {"snapshot": snap}}})[0].body

    def test_empty_is_honest(self):
        self.assertIn("No chain to show yet", self.render(None))

    def test_blocks_and_transactions_show(self):
        out = [{"amount": 1_900_000_000, "type": "key", "address": "trupx1qaddr"}, {"amount": 0, "type": "data", "data": "68656c6c6f"}]
        cb = {"txid": "c" * 64, "size": 100, "coinbase": True, "inputs": [], "outputs": out, "fee": None}
        sp = {"txid": "d" * 64, "size": 180, "coinbase": False, "inputs": [{"txid": "c" * 64, "index": 0}],
              "outputs": [{"amount": 150_000_000, "type": "post-quantum", "address": "trupx1qpq"}], "fee": 3920}
        blk = {"height": 7, "hash": "a" * 64, "prev": "9" * 64, "time": "2026-12-19 10:00 UTC", "size": 500, "txs": 2, "transactions": [cb, sp]}
        html = self.render({"network": "testnet", "time": "2026-12-19 16:06 UTC", "source": "a seed node", "blocks": [blk]})
        for want in ("a snapshot from one node", "a seed node", "2026-12-19 16:06 UTC", "19.00000000", "1.50000000",
                     "0.00003920", "coinbase", "hello", "post-quantum", "trupx1qaddr", 'href="#tx-' + "c" * 64):
            self.assertIn(want.lower(), html.lower(), want)

    def test_feed_url_only_when_configured(self):
        blk = {"height": 1, "hash": "a" * 64, "prev": "9" * 64, "time": "t", "size": 1, "txs": 0, "transactions": []}
        snap = {"network": "testnet", "time": "t", "source": "s", "blocks": [blk]}
        self.assertNotIn("data-feed", self.render(snap))
        ctx = {"site": {"explorer_feed": "https://testnet.rupaya.io/explorer.json"}, "data": {"explorer": {"snapshot": snap}}}
        self.assertIn('data-feed="https://testnet.rupaya.io/explorer.json"', pages.explorer(ctx)[0].body)


class FeedServer(unittest.TestCase):
    def test_serves_only_the_feed_files(self):
        import tempfile, threading, urllib.error, urllib.request
        from http.server import ThreadingHTTPServer
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
        import feed_server
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "explorer.json").write_text('{"snapshot": {}}')
            (Path(d) / "secret.txt").write_text("no")
            srv = ThreadingHTTPServer(("127.0.0.1", 0), feed_server.handler(Path(d)))
            threading.Thread(target=srv.serve_forever, daemon=True).start()
            base = f"http://127.0.0.1:{srv.server_address[1]}/"
            try:
                r = urllib.request.urlopen(base + "explorer.json?x=1")
                self.assertEqual(r.headers["Access-Control-Allow-Origin"], "*")
                self.assertEqual(r.read(), b'{"snapshot": {}}')
                for bad in ("secret.txt", "../explorer.json", "", "testnet.json"):
                    with self.assertRaises(urllib.error.HTTPError, msg=bad) as e:
                        urllib.request.urlopen(base + bad)
                    self.assertEqual(e.exception.code, 404)
            finally:
                srv.shutdown()
                srv.server_close()


if __name__ == "__main__":
    unittest.main()
