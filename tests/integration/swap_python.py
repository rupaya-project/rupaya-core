"""contrib/basicswap/rupx_swap.py against a real regtest node, as a BasicSwap module would use it: it
holds its own keys, claims a lock rupx-cli made, refunds a lock it made, and reads the secret back.
Run by test_swap_python.sh: swap_python.py <build dir> <work dir> <repo root>."""
import os
import subprocess
import sys

BIN, WORK, ROOT = sys.argv[1:4]
sys.path[:0] = [os.path.join(ROOT, "contrib", "basicswap"), os.path.join(ROOT, "tests", "vectors", "gen")]
import rupx_ref as ref  # noqa: E402  the independent reference (pure-Python BIP340 stands in for coincurve)
import rupx_swap as rs  # noqa: E402

SOCK = os.path.join(WORK, "node", "rpc.sock")
CLI = os.path.join(BIN, "src", "rupx-cli", "rupx-cli")


def fail(msg):
    print("FAIL:", msg)
    sys.exit(1)


def cli(*args, wallet=None):
    base = [CLI, "-regtest"] + ([f"-datadir={WORK}/{wallet}", f"-rpc={SOCK}"] if wallet else [f"-datadir={WORK}/node"])
    out = subprocess.run(base + [str(a) for a in args], capture_output=True, text=True)
    if out.returncode:
        fail(f"rupx-cli {' '.join(map(str, args))}: {out.stdout}{out.stderr}")
    return out.stdout


def field(text, name):
    import json
    for line in text.splitlines():
        try:
            obj = json.loads(line)
        except ValueError:
            continue
        if name in obj:
            return obj[name]
    fail(f"no {name} in {text}")


def sign(msg, sk):
    return ref.schnorr_sign(msg, sk, os.urandom(32))


def mine(n=1):
    cli("generate", n, MINE)


def send_fails(raw, why):
    try:
        rs.rpc(SOCK, "sendrawtransaction", raw.hex())
    except RuntimeError as e:
        return str(e)
    fail(f"{why} should be refused")


def find_lock(script, start):
    outs = rs.rpc(SOCK, "findoutputs", rs.PAY_SCRIPT, rs.script_hash(script).hex(), start)
    if len(outs) != 1:
        fail(f"one lock expected: {outs}")
    return outs[0]


def new_key():
    sk = os.urandom(32)
    return sk, ref.xonly_pubkey(sk)


# --- 1. Same bytes as the independent reference. ---------------------------------------------------
h, k1, k2 = os.urandom(32), os.urandom(32), os.urandom(32)
for lt in (1, 127, 128, 255, 256, 70000, 499999999):
    if rs.htlc_script(h, k1, lt, k2) != ref.tpl_htlc(h, k1, lt, k2):
        fail(f"HTLC script differs at locktime {lt}")
    if rs.parse_htlc(rs.htlc_script(h, k1, lt, k2)) != (h, k1, lt, k2):
        fail(f"HTLC parse at locktime {lt}")
if rs.parse_htlc(rs.htlc_script(h, k1, 9, k2) + b"\x00") is not None:
    fail("a script with extra bytes is not the template")
tx = {"version": 1, "inputs": [(os.urandom(32), 3, 0xFFFFFFFF), (os.urandom(32), 300, 5)],
      "outputs": [(123456789, 0, k1), (0, 2, b"note"), (10**16, 1, k2)], "locktime": 600000,
      "witnesses": [[os.urandom(64)], [b"", b"\x01", os.urandom(200)]]}
spent = [(5, 0, k1), (77, 1, k2)]
if rs.ser_full(tx) != ref.ser_full(tx) or rs.txid(tx) != ref.txid(tx) or rs.sighash(tx, spent, 1) != ref.sighash(tx, spent, 1):
    fail("transaction encoding differs from the reference")
if rs.ser_full(rs.parse_tx(rs.ser_full(tx))) != rs.ser_full(tx):
    fail("parse round trip")
if rs.key_address("regtest", k1) != ref.key_address("regtest", k1) or \
        rs.script_address("regtest", b"\x51") != ref.script_address("regtest", b"\x51"):
    fail("addresses differ from the reference")

MINE = field(cli("wallet", "mineaddress", wallet="a"), "mining_key")
height = lambda: rs.rpc(SOCK, "getinfo")["height"]  # noqa: E731

# --- 2. Claim: rupx-cli locks to our key; we claim with the secret, the watcher sees it. ---------
sk, x = new_key()
pre = os.urandom(32)
H0 = height()
lock = cli("swap", "lock", rs.sha256(pre).hex(), x.hex(), 20, 2, wallet="a")
script = bytes.fromhex(field(lock.splitlines()[-1], "script"))
parsed = rs.parse_htlc(script)
if not parsed or parsed[0] != rs.sha256(pre) or parsed[1] != x:
    fail("the lock is not the HTLC we agreed on")
mine()
o = find_lock(script, H0)
if o["amount"] != 200000000 or o["confirmations"] != 1:
    fail(f"lock amount or depth: {o}")
lt, vout, amount = bytes.fromhex(o["txid"]), o["index"], o["amount"]
try:
    rs.spend_htlc(lt, vout, amount, script, rs.PATH_CLAIM, x, sk, sign, os.urandom(32))
    fail("a wrong preimage should not build")
except ValueError:
    pass
other_sk, _ = new_key()
send_fails(rs.spend_htlc(lt, vout, amount, script, rs.PATH_CLAIM, x, other_sk, sign, pre), "a claim signed by another key")
send_fails(rs.spend_htlc(lt, vout, amount, script, rs.PATH_REFUND, x, sk, sign), "a refund by the recipient")
raw = rs.spend_htlc(lt, vout, amount, script, rs.PATH_CLAIM, x, sk, sign, pre)
claim_id = rs.rpc(SOCK, "sendrawtransaction", raw.hex())
if claim_id != rs.txid(rs.parse_tx(raw)).hex():
    fail("txid differs from the node's")
mine()
spend = find_lock(script, H0)["spent_by"]
if not spend or spend["txid"] != claim_id or rs.find_preimage(spend["witness"], rs.sha256(pre)) != pre:
    fail(f"the watcher should read the secret from the claim: {spend}")
coin = rs.rpc(SOCK, "gettxout", claim_id, 0)
if not coin or coin["payload"] != x.hex() or not 199990000 < coin["amount"] < 200000000:
    fail(f"the claim should pay our key, less a small fee: {coin}")

# --- 3. Refund: we lock (rupx-cli funds the script address); too early is refused, then it works. ---
sk2, x2 = new_key()
their = bytes.fromhex(field(cli("swap", "key", wallet="a"), "key"))
T = height() + 4
script2 = rs.htlc_script(rs.sha256(os.urandom(32)), their, T, x2)
H1 = height()
cli("send", rs.script_address("regtest", script2), 1, wallet="a")
mine()
o2 = find_lock(script2, H1)
args2 = (bytes.fromhex(o2["txid"]), o2["index"], o2["amount"], script2, rs.PATH_REFUND, x2, sk2, sign)
err = send_fails(rs.spend_htlc(*args2), "a refund before the lock height")
if "LOCKED" not in err:
    fail(f"an early refund should be LOCKED, got {err}")
while height() + 1 < T:  # until the next block is at the lock height
    mine()
refund_id = rs.rpc(SOCK, "sendrawtransaction", rs.spend_htlc(*args2).hex())
mine()
s2 = find_lock(script2, H1)["spent_by"]
if not s2 or s2["txid"] != refund_id or rs.find_preimage(s2["witness"], parsed[0]) is not None:
    fail(f"the refund should spend the lock and reveal no secret: {s2}")
print("OK: Python swap module against rupxd")
