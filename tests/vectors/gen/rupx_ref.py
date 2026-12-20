"""Independent Python reference for Rupaya (RUPX) SPEC.md rules.

Written from SPEC.md only, never from the C code, so the two implementations check each other.
Uses only the Python standard library (hashlib for SHA-256, which is independent of libsecp256k1).
"""
import hashlib


class Invalid(Exception):
    """A rule violation; .code is the SPEC.md error name."""

    def __init__(self, code):
        super().__init__(code)
        self.code = code


# §1.2 Varint
def varint_encode(n):
    if not 0 <= n < 1 << 64:
        raise ValueError("out of range")
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def varint_decode(buf, pos=0):
    """Return (value, new_pos) or raise Invalid."""
    value = 0
    for i in range(10):
        if pos + i >= len(buf):
            raise Invalid("TRUNCATED")
        b = buf[pos + i]
        if i == 9 and b > 0x01:
            raise Invalid("OVERFLOW")
        value |= (b & 0x7F) << (7 * i)
        if not b & 0x80:
            if i > 0 and b == 0:
                raise Invalid("NONMINIMAL")
            return value, pos + i + 1
    raise Invalid("OVERFLOW")


# §1.4 Hashes
def sha256(m):
    return hashlib.sha256(m).digest()


def sha256d(m):
    return sha256(sha256(m))


def tagged_hash(tag, m):
    t = sha256(tag.encode("ascii"))
    return sha256(t + t + m)


# §2 Transactions
MAX_SUPPLY = 10**16
MAX_IO = 2500
MAX_TX_SIZE = 1_000_000
MAX_WITNESS_ITEMS = 100
MAX_WITNESS_ITEM = 10_000
PAY_KEY, PAY_SCRIPT, NULL_DATA, PAY_PQ = 0, 1, 2, 3
ZERO32 = bytes(32)


class Reader:
    def __init__(self, buf):
        self.buf, self.pos = buf, 0

    def raw(self, n):
        if self.pos + n > len(self.buf):
            raise Invalid("TRUNCATED")
        b = self.buf[self.pos:self.pos + n]
        self.pos += n
        return b

    def u8(self):
        return self.raw(1)[0]

    def varint(self):
        v, self.pos = varint_decode(self.buf, self.pos)
        return v

    def bytes_(self, max_len):
        n = self.varint()
        if n > max_len:
            raise Invalid("TOO_LONG")
        return self.raw(n)

    def remaining(self):
        return len(self.buf) - self.pos


def ser_output(o):
    amount, typ, payload = o
    out = varint_encode(amount) + bytes([typ])
    return out + (varint_encode(len(payload)) + payload if typ == NULL_DATA else payload)


def ser_base(tx):
    out = varint_encode(tx["version"]) + varint_encode(len(tx["inputs"]))
    for prev_txid, prev_index, sequence in tx["inputs"]:
        out += prev_txid + varint_encode(prev_index) + varint_encode(sequence)
    out += varint_encode(len(tx["outputs"]))
    for o in tx["outputs"]:
        out += ser_output(o)
    return out + varint_encode(tx["locktime"])


def ser_full(tx):
    out = ser_base(tx)
    for items in tx["witnesses"]:
        out += varint_encode(len(items))
        for it in items:
            out += varint_encode(len(it)) + it
    return out


def parse_tx(buf):
    """Parse per §2.1–§2.2. Returns dict; raises Invalid."""
    if len(buf) > MAX_TX_SIZE:
        raise Invalid("TX_TOO_LARGE")
    r = Reader(buf)
    tx = {"version": r.varint(), "inputs": [], "outputs": [], "witnesses": []}
    n_in = r.varint()
    if n_in == 0:
        raise Invalid("NO_INPUTS")
    if n_in > MAX_IO:
        raise Invalid("TOO_MANY")
    for _ in range(n_in):
        prev = r.raw(32)
        idx, seq = r.varint(), r.varint()
        if idx > 0xFFFFFFFF or seq > 0xFFFFFFFF:
            raise Invalid("RANGE")
        tx["inputs"].append((prev, idx, seq))
    n_out = r.varint()
    if n_out == 0:
        raise Invalid("NO_OUTPUTS")
    if n_out > MAX_IO:
        raise Invalid("TOO_MANY")
    for _ in range(n_out):
        amount = r.varint()
        if amount > MAX_SUPPLY:
            raise Invalid("AMOUNT_RANGE")
        typ = r.u8()
        if typ in (PAY_KEY, PAY_SCRIPT, PAY_PQ):
            payload = r.raw(32)
        elif typ == NULL_DATA:
            payload = r.bytes_(80)
            if amount != 0:
                raise Invalid("NULL_DATA_AMOUNT")
        else:
            raise Invalid("OUTPUT_TYPE")
        tx["outputs"].append((amount, typ, payload))
    tx["locktime"] = r.varint()
    base_len = r.pos
    for _ in range(n_in):
        n = r.varint()
        if n > MAX_WITNESS_ITEMS:
            raise Invalid("TOO_MANY")
        tx["witnesses"].append([r.bytes_(MAX_WITNESS_ITEM) for _ in range(n)])
    if r.pos != len(buf):
        raise Invalid("TRAILING_DATA")
    # §2.2 coinbase form
    first_prev = tx["inputs"][0][0]
    if first_prev == ZERO32:
        w = tx["witnesses"][0]
        if n_in != 1 or tx["inputs"][0][2] != 0 or len(w) > 1 or (w and len(w[0]) > 100):
            raise Invalid("COINBASE_FORM")
    elif any(p == ZERO32 for p, _, _ in tx["inputs"]):
        raise Invalid("COINBASE_FORM")
    tx["base_len"] = base_len
    return tx


def txid(tx):
    return tagged_hash("RUPX/tx", ser_base(tx))


def wtxid(tx):
    return tagged_hash("RUPX/wtx", ser_full(tx))


def script_hash(script):
    return tagged_hash("RUPX/script", script)


def sighash(tx, spent, index):
    """§2.6: spent = list of (amount, type, payload), one per input."""
    m = bytes([0]) + ser_base(tx) + b"".join(ser_output(o) for o in spent) + varint_encode(index)
    return tagged_hash("RUPX/sig", m)


# §1.5 BIP340 (pure Python, written from the BIP; independent of libsecp256k1)
SECP_P = 2**256 - 2**32 - 977
SECP_N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
SECP_G = (0x79BE667EF9DCBBAC55A06295CE870B07029BFCDB2DCE28D959F2815B16F81798,
          0x483ADA7726A3C4655DA4FBFC0E1108A8FD17B448A68554199C47D08FFB10D4B8)
assert (SECP_G[1] ** 2 - SECP_G[0] ** 3 - 7) % SECP_P == 0, "G not on curve"


def _point_add(a, b):
    if a is None:
        return b
    if b is None:
        return a
    if a[0] == b[0] and a[1] != b[1]:
        return None
    if a == b:
        lam = 3 * a[0] * a[0] * pow(2 * a[1], SECP_P - 2, SECP_P) % SECP_P
    else:
        lam = (b[1] - a[1]) * pow(b[0] - a[0], SECP_P - 2, SECP_P) % SECP_P
    x = (lam * lam - a[0] - b[0]) % SECP_P
    return (x, (lam * (a[0] - x) - a[1]) % SECP_P)


def _point_mul(pt, k):
    r = None
    while k:
        if k & 1:
            r = _point_add(r, pt)
        pt = _point_add(pt, pt)
        k >>= 1
    return r


def _lift_x(x):
    if x >= SECP_P:
        return None
    y_sq = (pow(x, 3, SECP_P) + 7) % SECP_P
    y = pow(y_sq, (SECP_P + 1) // 4, SECP_P)
    if pow(y, 2, SECP_P) != y_sq:
        return None
    return (x, y if y % 2 == 0 else SECP_P - y)


def _b32(x):
    return x.to_bytes(32, "big")


def xonly_pubkey(seckey):
    return _b32(_point_mul(SECP_G, int.from_bytes(seckey, "big"))[0])


def schnorr_sign(msg, seckey, aux):
    d0 = int.from_bytes(seckey, "big")
    if not 1 <= d0 < SECP_N:
        raise ValueError("bad seckey")
    P = _point_mul(SECP_G, d0)
    d = d0 if P[1] % 2 == 0 else SECP_N - d0
    t = bytes(a ^ b for a, b in zip(_b32(d), tagged_hash("BIP0340/aux", aux)))
    k0 = int.from_bytes(tagged_hash("BIP0340/nonce", t + _b32(P[0]) + msg), "big") % SECP_N
    if k0 == 0:
        raise ValueError("k0 = 0")
    R = _point_mul(SECP_G, k0)
    k = k0 if R[1] % 2 == 0 else SECP_N - k0
    e = int.from_bytes(tagged_hash("BIP0340/challenge", _b32(R[0]) + _b32(P[0]) + msg), "big") % SECP_N
    return _b32(R[0]) + _b32((k + e * d) % SECP_N)


def schnorr_verify(msg, pubkey, sig):
    if len(pubkey) != 32 or len(sig) != 64 or len(msg) != 32:
        return False
    P = _lift_x(int.from_bytes(pubkey, "big"))
    r, s = int.from_bytes(sig[:32], "big"), int.from_bytes(sig[32:], "big")
    if P is None or r >= SECP_P or s >= SECP_N:
        return False
    e = int.from_bytes(tagged_hash("BIP0340/challenge", sig[:32] + pubkey + msg), "big") % SECP_N
    R = _point_add(_point_mul(SECP_G, s), _point_mul(P, SECP_N - e))
    return R is not None and R[1] % 2 == 0 and R[0] == r


# §3 Script VM
MAX_SCRIPT = 10_000
MAX_PUSH = 520
MAX_STACK = 1000
MAX_IF_DEPTH = 32
LOCKTIME_THRESHOLD = 500_000_000
NUM_MAX = 2**63 - 1

OP_NAMES = {
    0x00: "0", 0x4c: "PUSHDATA1", 0x4d: "PUSHDATA2", 0x4f: "1NEGATE",
    0x63: "IF", 0x64: "NOTIF", 0x67: "ELSE", 0x68: "ENDIF", 0x69: "VERIFY", 0x6a: "RETURN",
    0x6b: "TOALTSTACK", 0x6c: "FROMALTSTACK", 0x74: "DEPTH", 0x75: "DROP", 0x76: "DUP",
    0x77: "NIP", 0x78: "OVER", 0x79: "PICK", 0x7b: "ROT", 0x7c: "SWAP", 0x82: "SIZE",
    0x87: "EQUAL", 0x88: "EQUALVERIFY", 0x91: "NOT", 0x92: "0NOTEQUAL", 0x93: "ADD", 0x94: "SUB",
    0x9a: "BOOLAND", 0x9b: "BOOLOR", 0x9c: "NUMEQUAL", 0x9d: "NUMEQUALVERIFY",
    0x9f: "LESSTHAN", 0xa0: "GREATERTHAN", 0xa3: "MIN", 0xa4: "MAX", 0xa5: "WITHIN",
    0xa8: "SHA256", 0xaa: "HASH256", 0xac: "CHECKSIG", 0xad: "CHECKSIGVERIFY", 0xba: "CHECKSIGADD",
    0xb1: "CHECKLOCKTIMEVERIFY", 0xb2: "CHECKSEQUENCEVERIFY",
}
for _i in range(1, 0x4c):
    OP_NAMES[_i] = "PUSH%d" % _i
for _i in range(1, 17):
    OP_NAMES[0x50 + _i] = str(_i)
OPS = {v: k for k, v in OP_NAMES.items()}
SIG_OPS = (0xac, 0xad, 0xba)


def num_encode(n):
    if n == 0:
        return b""
    neg, m = n < 0, abs(n)
    out = bytearray()
    while m:
        out.append(m & 0xFF)
        m >>= 8
    if out[-1] & 0x80:
        out.append(0x80 if neg else 0x00)
    elif neg:
        out[-1] |= 0x80
    return bytes(out)


def num_decode(b):
    if len(b) > 8:
        raise Invalid("NUM_ENCODING")
    if not b:
        return 0
    if b[-1] & 0x7F == 0 and (len(b) == 1 or not b[-2] & 0x80):
        raise Invalid("NUM_ENCODING")
    v = int.from_bytes(b, "little")
    if b[-1] & 0x80:
        return -(v & ~(0x80 << (8 * (len(b) - 1))))
    return v


def cast_bool(b):
    for i, c in enumerate(b):
        if c != 0:
            return not (i == len(b) - 1 and c == 0x80)
    return False


def decode_script(script):
    """§3.3 step 1: list of (opcode, push data or None)."""
    ops, i = [], 0
    while i < len(script):
        op = script[i]
        i += 1
        if 0x01 <= op <= 0x4b:
            n = op
        elif op == 0x4c:
            if i + 1 > len(script):
                raise Invalid("TRUNCATED")
            n, i = script[i], i + 1
        elif op == 0x4d:
            if i + 2 > len(script):
                raise Invalid("TRUNCATED")
            n, i = int.from_bytes(script[i:i + 2], "little"), i + 2
        else:
            ops.append((op, None))
            continue
        if i + n > len(script):
            raise Invalid("TRUNCATED")
        if n > MAX_PUSH:
            raise Invalid("PUSH_SIZE")
        ops.append((op, script[i:i + n]))
        i += n
    return ops


def vm_run(sighash, locktime, sequence, witness_items, witness_len):
    """§3. Returns True or raises Invalid. witness_items includes the script last."""
    if not witness_items:
        raise Invalid("SCRIPT_SIZE")
    script = witness_items[-1]
    if len(script) > MAX_SCRIPT:
        raise Invalid("SCRIPT_SIZE")
    ops = decode_script(script)
    if any(0xC0 <= op <= 0xFE for op, _ in ops):
        return True
    if any(op not in OP_NAMES for op, _ in ops):
        raise Invalid("BAD_OPCODE")
    stack = list(witness_items[:-1])
    if any(len(x) > MAX_PUSH for x in stack):
        raise Invalid("PUSH_SIZE")
    if len(stack) > MAX_STACK:
        raise Invalid("STACK_SIZE")
    alt, cond = [], []
    budget = 50 + witness_len

    def pop(s=stack):
        if not s:
            raise Invalid("STACK_UNDERFLOW")
        return s.pop()

    def popn():
        return num_decode(pop())

    def pushn(n):
        if not -NUM_MAX <= n <= NUM_MAX:
            raise Invalid("NUM_OVERFLOW")
        stack.append(num_encode(n))

    def check_sig(sig, pk):
        if len(pk) != 32:
            raise Invalid("BAD_PUBKEY")
        if not sig:
            return False
        if len(sig) != 64 or not schnorr_verify(sighash, pk, sig):
            raise Invalid("INVALID_SIG")
        return True

    for op, data in ops:
        executing = all(cond)
        if not executing and op not in (0x63, 0x64, 0x67, 0x68):
            continue
        if executing:
            cost = 1
            if op in SIG_OPS:
                # The signature is below pk (and below n for CHECKSIGADD).
                depth = 3 if op == 0xBA else 2
                cost = 50 if len(stack) >= depth and stack[-depth] else 1
            budget -= cost
            if budget < 0:
                raise Invalid("BUDGET")
        if op in (0x63, 0x64):
            if executing:
                v = pop()
                if v not in (b"", b"\x01"):
                    raise Invalid("MINIMALIF")
                b = v == b"\x01"
                cond.append(b if op == 0x63 else not b)
            else:
                cond.append(False)
            if len(cond) > MAX_IF_DEPTH:
                raise Invalid("IF_DEPTH")
            continue
        if op == 0x67:
            if not cond:
                raise Invalid("UNBALANCED_IF")
            # Only toggle if every outer branch is executing (Bitcoin semantics).
            if all(cond[:-1]):
                cond[-1] = not cond[-1]
            continue
        if op == 0x68:
            if not cond:
                raise Invalid("UNBALANCED_IF")
            cond.pop()
            continue
        if data is not None:
            stack.append(data)
        elif op == 0x00:
            stack.append(b"")
        elif op == 0x4F:
            pushn(-1)
        elif 0x51 <= op <= 0x60:
            pushn(op - 0x50)
        elif op == 0x69:
            if not cast_bool(pop()):
                raise Invalid("VERIFY")
        elif op == 0x6A:
            raise Invalid("RETURN")
        elif op == 0x6B:
            alt.append(pop())
        elif op == 0x6C:
            stack.append(pop(alt))
        elif op == 0x74:
            pushn(len(stack))
        elif op == 0x75:
            pop()
        elif op == 0x76:
            x = pop(); stack += [x, x]
        elif op == 0x77:
            b, a = pop(), pop(); stack.append(b)
        elif op == 0x78:
            b, a = pop(), pop(); stack += [a, b, a]
        elif op == 0x79:
            n = popn()
            if n < 0 or n >= len(stack):
                raise Invalid("STACK_UNDERFLOW")
            stack.append(stack[-1 - n])
        elif op == 0x7B:
            c, b, a = pop(), pop(), pop(); stack += [b, c, a]
        elif op == 0x7C:
            b, a = pop(), pop(); stack += [b, a]
        elif op == 0x82:
            x = pop(); stack.append(x); pushn(len(x))
        elif op in (0x87, 0x88):
            b, a = pop(), pop()
            if op == 0x88:
                if a != b:
                    raise Invalid("EQUALVERIFY")
            else:
                stack.append(b"\x01" if a == b else b"")
        elif op in (0x91, 0x92):
            n = popn(); pushn(int(n == 0) if op == 0x91 else int(n != 0))
        elif op in (0x93, 0x94, 0x9A, 0x9B, 0x9C, 0x9D, 0x9F, 0xA0, 0xA3, 0xA4):
            b, a = popn(), popn()
            r = {0x93: a + b, 0x94: a - b, 0x9A: int(a != 0 and b != 0), 0x9B: int(a != 0 or b != 0),
                 0x9C: int(a == b), 0x9D: int(a == b), 0x9F: int(a < b), 0xA0: int(a > b),
                 0xA3: min(a, b), 0xA4: max(a, b)}[op]
            if op == 0x9D:
                if not r:
                    raise Invalid("NUMEQUALVERIFY")
            else:
                pushn(r)
        elif op == 0xA5:
            mx, mn, x = popn(), popn(), popn(); pushn(int(mn <= x < mx))
        elif op == 0xA8:
            stack.append(sha256(pop()))
        elif op == 0xAA:
            stack.append(sha256d(pop()))
        elif op in (0xAC, 0xAD):
            pk, sig = pop(), pop()
            ok = check_sig(sig, pk)
            if op == 0xAD:
                if not ok:
                    raise Invalid("CHECKSIGVERIFY")
            else:
                stack.append(b"\x01" if ok else b"")
        elif op == 0xBA:
            pk, n, sig = pop(), popn(), pop()
            pushn(n + 1 if check_sig(sig, pk) else n)
        elif op == 0xB1:
            if not stack:
                raise Invalid("STACK_UNDERFLOW")
            t = num_decode(stack[-1])
            same = (t < LOCKTIME_THRESHOLD) == (locktime < LOCKTIME_THRESHOLD)
            if t < 0 or not same or t > locktime:
                raise Invalid("LOCKTIME")
        elif op == 0xB2:
            if not stack:
                raise Invalid("STACK_UNDERFLOW")
            n = num_decode(stack[-1])
            if n < 0:
                raise Invalid("SEQUENCE")
            if not n & (1 << 31):
                if sequence & (1 << 31) or (n ^ sequence) & (1 << 22) or (sequence & 0xFFFF) < (n & 0xFFFF):
                    raise Invalid("SEQUENCE")
        if len(stack) + len(alt) > MAX_STACK:
            raise Invalid("STACK_SIZE")
        if any(len(x) > MAX_PUSH for x in stack[-1:]):
            raise Invalid("PUSH_SIZE")
    if cond:
        raise Invalid("UNBALANCED_IF")
    if len(stack) != 1:
        raise Invalid("CLEANSTACK")
    if not cast_bool(stack[0]):
        raise Invalid("EVAL_FALSE")
    return True


def assemble(*parts):
    """Build a script: ints are opcodes (use OPS['NAME']), bytes are minimal pushes."""
    out = bytearray()
    for p in parts:
        if isinstance(p, int):
            out.append(p)
        elif isinstance(p, str):
            out.append(OPS[p])
        else:
            n = len(p)
            if n <= 0x4B:
                out += bytes([n]) + p
            elif n <= 0xFF:
                out += bytes([0x4C, n]) + p
            else:
                out += bytes([0x4D]) + n.to_bytes(2, "little") + p
    return bytes(out)


def ser_witness(items):
    return varint_encode(len(items)) + b"".join(varint_encode(len(x)) + x for x in items)


# §2.4, §2.5, §2.7, §2.8 contextual validation
COINBASE_MATURITY = 180


def is_coinbase(tx):
    return tx["inputs"][0][0] == ZERO32


def check_relative_lock(sequence, height, coin_height, mtp):
    if sequence & (1 << 31):
        return True
    v = sequence & 0xFFFF
    if sequence & (1 << 22):
        return mtp(height - 1) - mtp(coin_height - 1) >= v * 512
    return height - coin_height >= v


def check_absolute_lock(locktime, height, mtp):
    if locktime == 0:
        return True
    if locktime < LOCKTIME_THRESHOLD:
        return height >= locktime
    return mtp(height - 1) >= locktime


def validate_tx(tx, coins, height, mtp):
    """coins[i] = None (missing) or (amount, type, payload, coin_height, coin_is_coinbase).
    Returns the fee or raises Invalid."""
    if is_coinbase(tx):
        raise Invalid("COINBASE_FORM")
    seen = set()
    for prev, idx, _ in tx["inputs"]:
        if (prev, idx) in seen:
            raise Invalid("DUPLICATE_INPUT")
        seen.add((prev, idx))
    for c in coins:
        if c is None or (c[4] and c[3] == 0):  # §2.8: genesis coinbase outputs never spendable
            raise Invalid("MISSING_INPUT")
        if c[1] == NULL_DATA:
            raise Invalid("OUTPUT_TYPE")
    for c in coins:
        if c[4] and height < c[3] + COINBASE_MATURITY:
            raise Invalid("IMMATURE")
    total_in = sum(c[0] for c in coins)
    total_out = sum(o[0] for o in tx["outputs"])
    if total_in > MAX_SUPPLY or total_out > MAX_SUPPLY:
        raise Invalid("AMOUNT_RANGE")
    if total_out > total_in:
        raise Invalid("OUTPUTS_EXCEED_INPUTS")
    if not check_absolute_lock(tx["locktime"], height, mtp):
        raise Invalid("LOCKED")
    spent = [(c[0], c[1], c[2]) for c in coins]
    for i, ((_, _, seq), c, items) in enumerate(zip(tx["inputs"], coins, tx["witnesses"])):
        if not check_relative_lock(seq, height, c[3], mtp):
            raise Invalid("LOCKED")
        sh = sighash(tx, spent, i)
        if c[1] == PAY_KEY:
            if len(items) != 1 or len(items[0]) != 64 or not schnorr_verify(sh, c[2], items[0]):
                raise Invalid("INVALID_SIG")
        elif c[1] == PAY_PQ:
            if len(items) != 1 or len(items[0]) != SLH_SIG_LEN or not slh_verify(c[2], sh, items[0]):
                raise Invalid("INVALID_SIG")
        else:
            if not items or script_hash(items[-1]) != c[2]:
                raise Invalid("SCRIPT_HASH")
            vm_run(sh, tx["locktime"], seq, items, len(ser_witness(items)))
    return total_in - total_out


# §4 Blocks
MAX_BLOCK_SIZE = 1_000_000
HEADER_CORE_LEN = 88
WITNESS_TAG = b"RPXW"


def ser_header(hd):
    core = (hd["version"].to_bytes(4, "little") + hd["prev_hash"] + hd["merkle_root"] +
            hd["timestamp"].to_bytes(8, "little") + hd["target"].to_bytes(4, "little") +
            hd["nonce"].to_bytes(8, "little"))
    assert len(core) == HEADER_CORE_LEN
    return core + bytes([hd["pow_type"]])


def block_hash(hd):
    return tagged_hash("RUPX/block", ser_header(hd)[:HEADER_CORE_LEN])


def mth(leaves):
    """§4.2 RFC 6962-style Merkle tree hash."""
    n = len(leaves)
    assert n >= 1
    if n == 1:
        return tagged_hash("RUPX/leaf", leaves[0])
    k = 1
    while k * 2 < n:
        k *= 2
    return tagged_hash("RUPX/node", mth(leaves[:k]) + mth(leaves[k:]))


def merkle_path(leaves, m):
    """§4.2 inclusion proof for leaf m (RFC 9162 §2.1.3.1, with RUPX tags): sibling hashes, leaf first."""
    n = len(leaves)
    if n == 1:
        return []
    k = 1
    while k * 2 < n:
        k *= 2
    if m < k:
        return merkle_path(leaves[:k], m) + [mth(leaves[k:])]
    return merkle_path(leaves[k:], m - k) + [mth(leaves[:k])]


def merkle_verify(leaf, m, n, path, root):
    """RFC 9162 §2.1.3.2 verification of merkle_path."""
    if m >= n:
        return False
    fn, sn, r = m, n - 1, tagged_hash("RUPX/leaf", leaf)
    for p in path:
        if sn == 0:
            return False
        if fn & 1 or fn == sn:
            r = tagged_hash("RUPX/node", p + r)
            if not fn & 1:
                while not fn & 1 and fn != 0:
                    fn >>= 1
                    sn >>= 1
        else:
            r = tagged_hash("RUPX/node", r + p)
        fn >>= 1
        sn >>= 1
    return sn == 0 and r == root


def witness_commitment(txs):
    return mth([ZERO32] + [wtxid(t) for t in txs[1:]])


def ser_block(hd, txs):
    return ser_header(hd) + varint_encode(len(txs)) + b"".join(ser_full(t) for t in txs)


def parse_block(buf):
    """§4.3 context-free checks. Returns (header dict, [tx dicts])."""
    if len(buf) > MAX_BLOCK_SIZE:
        raise Invalid("BLOCK_TOO_LARGE")
    r = Reader(buf)
    core = r.raw(HEADER_CORE_LEN)
    hd = {"version": int.from_bytes(core[0:4], "little"), "prev_hash": core[4:36],
          "merkle_root": core[36:68], "timestamp": int.from_bytes(core[68:76], "little"),
          "target": int.from_bytes(core[76:80], "little"), "nonce": int.from_bytes(core[80:88], "little"),
          "pow_type": r.u8()}
    if hd["pow_type"] not in (0, 1):
        raise Invalid("POW_TYPE")
    if hd["pow_type"] == 1:
        hd["auxpow"] = r.bytes_(4000)  # §5.5 proof, checked in context
    n = r.varint()
    if n == 0:
        raise Invalid("NO_TXS")
    txs = []
    for _ in range(n):
        start = r.pos
        # Each transaction's length is found by parsing; parse_tx needs exact bytes.
        end = _tx_end(buf, start)
        txs.append(parse_tx(buf[start:end]))
        r.pos = end
    if r.pos != len(buf):
        raise Invalid("TRAILING_DATA")
    if not is_coinbase(txs[0]) or any(is_coinbase(t) for t in txs[1:]):
        raise Invalid("BAD_COINBASE")
    if mth([txid(t) for t in txs]) != hd["merkle_root"]:
        raise Invalid("BAD_MERKLE")
    commits = [o for o in txs[0]["outputs"] if o[1] == NULL_DATA and len(o[2]) == 36 and o[2][:4] == WITNESS_TAG]
    if len(commits) != 1 or commits[0][2][4:] != witness_commitment(txs):
        raise Invalid("BAD_WITNESS_COMMITMENT")
    return hd, txs


def _tx_end(buf, start):
    """Find where the transaction starting at buf[start] ends, by walking §2.1."""
    r = Reader(buf)
    r.pos = start
    r.varint()
    n_in = r.varint()
    if n_in == 0:
        raise Invalid("NO_INPUTS")
    if n_in > MAX_IO:
        raise Invalid("TOO_MANY")
    for _ in range(n_in):
        r.raw(32); r.varint(); r.varint()
    n_out = r.varint()
    if n_out == 0:
        raise Invalid("NO_OUTPUTS")
    if n_out > MAX_IO:
        raise Invalid("TOO_MANY")
    for _ in range(n_out):
        r.varint()
        typ = r.u8()
        if typ in (PAY_KEY, PAY_SCRIPT, PAY_PQ):
            r.raw(32)
        elif typ == NULL_DATA:
            r.bytes_(80)
        else:
            raise Invalid("OUTPUT_TYPE")
    r.varint()
    for _ in range(n_in):
        n = r.varint()
        if n > MAX_WITNESS_ITEMS:
            raise Invalid("TOO_MANY")
        for _ in range(n):
            r.bytes_(MAX_WITNESS_ITEM)
    return r.pos


# §5 Consensus
MINT_BLOCKS = 525_600
SUBSIDY = 19_025_875_190
SUBSIDY_REMAINDER = 136_000
POW_LIMIT = {"mainnet": 0x1F00FFFF, "testnet": 0x1F00FFFF, "regtest": 0x207FFFFF}
LWMA_T, LWMA_N = 120, 72
FTL = 360


def subsidy(h):
    if h == 0 or h > MINT_BLOCKS:
        return 0
    return SUBSIDY + (SUBSIDY_REMAINDER if h == MINT_BLOCKS else 0)


def compact_decode(c):
    e, m = c >> 24, c & 0x007FFFFF
    if c & 0x00800000:
        raise Invalid("BAD_TARGET")
    t = m >> (8 * (3 - e)) if e <= 3 else m << (8 * (e - 3))
    if t == 0 or t >= 2**256:
        raise Invalid("BAD_TARGET")
    return t


def compact_encode(t):
    size = (t.bit_length() + 7) // 8
    m = t >> (8 * (size - 3)) if size > 3 else t << (8 * (3 - size))
    if m & 0x00800000:
        m >>= 8
        size += 1
    return (size << 24) | m


def work(target):
    return 2**256 // (target + 1)


def lwma_next(timestamps, targets, pow_limit_c):
    """timestamps/targets: lists indexed by height for heights 0..L. Returns compact for L+1."""
    L = len(timestamps) - 1
    limit = compact_decode(pow_limit_c)
    if L < LWMA_N:
        return pow_limit_c
    T, N = LWMA_T, LWMA_N
    k = N * (N + 1) * T // 2
    prev = timestamps[L - N]
    t = s = 0
    for j in range(1, N + 1):
        i = L - N + j
        this = max(timestamps[i], prev + 1)
        t += j * min(6 * T, this - prev)
        prev = this
        s += compact_decode(targets[i]) // (k * N)
    nxt = t * s
    if nxt > limit or nxt >= 2**256:
        nxt = limit
    return compact_encode(nxt)


def mtp(timestamps, h):
    window = sorted(timestamps[max(0, h - 10):h + 1])
    return window[len(window) // 2]


def seed_height(H):
    return 0 if H <= 2048 + 64 else (H - 64 - 1) & ~(2048 - 1)


# §8 Upgrades
VB_WINDOW, VB_THRESHOLD = 5040, 4536
VB_DEFINED, VB_STARTED, VB_LOCKED_IN, VB_ACTIVE, VB_FAILED = range(5)


def vb_signals(version, bit):
    return version >> 29 == 1 and (version >> bit) & 1 == 1


def vb_state(bit, start, timeout, version_at, h):
    """State of the deployment for the block at height h; version_at(x) gives block x's version."""
    s = VB_DEFINED
    for p in range(VB_WINDOW, h - h % VB_WINDOW + 1, VB_WINDOW):
        if s == VB_DEFINED:
            s = VB_FAILED if p >= timeout else VB_STARTED if p >= start else s
        elif s == VB_STARTED:
            n = sum(vb_signals(version_at(x), bit) for x in range(p - VB_WINDOW, p))
            s = VB_LOCKED_IN if n >= VB_THRESHOLD else VB_FAILED if p >= timeout else s
        elif s == VB_LOCKED_IN:
            s = VB_ACTIVE
    return s


# §6 Envelope
MAGIC = {"mainnet": b"RUPX", "testnet": b"rupt", "regtest": b"rupr"}
MAX_PAYLOAD = 2 * 1024 * 1024


def env_encode(net, typ, payload):
    return MAGIC[net] + bytes([typ]) + varint_encode(len(payload)) + payload + sha256(payload)[:4]


def env_decode(net, buf):
    """Returns (type, payload, consumed) or raises Invalid (TRUNCATED = need more bytes)."""
    if len(buf) < 4:
        raise Invalid("TRUNCATED")
    if buf[:4] != MAGIC[net]:
        raise Invalid("BAD_MAGIC")
    if len(buf) < 5:
        raise Invalid("TRUNCATED")
    typ = buf[4]
    n, pos = varint_decode(buf, 5)
    if n > MAX_PAYLOAD:
        raise Invalid("TOO_LONG")
    if len(buf) < pos + n + 4:
        raise Invalid("TRUNCATED")
    payload = buf[pos:pos + n]
    if buf[pos + n:pos + n + 4] != sha256(payload)[:4]:
        raise Invalid("BAD_CHECKSUM")
    return typ, payload, pos + n + 4


# §9 Silent payments (wallet protocol)
def ser33(P):
    return bytes([2 + (P[1] & 1)]) + _b32(P[0])


def parse33(b):
    x = int.from_bytes(b[1:], "big")
    P = _lift_x(x)
    if P is None or b[0] not in (2, 3):
        raise ValueError("bad point")
    return P if (P[1] & 1) == (b[0] & 1) else (P[0], SECP_P - P[1])


def sp_input_hash(outpoints, input_xonly):
    """outpoints: list of 36-byte txid||u32LE; input_xonly: x-only keys of eligible inputs."""
    A = None
    for x in input_xonly:
        A = _point_add(A, _lift_x(int.from_bytes(x, "big")))
    if A is None:
        return None, None
    h = int.from_bytes(tagged_hash("RUPX/sp-inputs", min(outpoints) + ser33(A)), "big") % SECP_N
    return (h if h else None), A


def sp_sender_secret(secrets):
    a = 0
    for sk in secrets:
        d = int.from_bytes(sk, "big")
        if _point_mul(SECP_G, d)[1] & 1:
            d = SECP_N - d
        a = (a + d) % SECP_N
    return a


def sp_output(S, k, B_spend):
    t = int.from_bytes(tagged_hash("RUPX/sp-shared", ser33(S) + k.to_bytes(4, "big")), "big")
    assert t < SECP_N
    P = _point_add(B_spend, _point_mul(SECP_G, t))
    return _b32(P[0]), t


def sp_send(secrets, outpoints, B_scan, B_spend, n_out):
    xonly = [xonly_pubkey(sk) for sk in secrets]
    ih, A = sp_input_hash(outpoints, xonly)
    a = sp_sender_secret(secrets)
    S = _point_mul(B_scan, ih * a % SECP_N)
    return [sp_output(S, k, B_spend) for k in range(n_out)], _point_mul(A, ih)


def sp_receive(b_scan, b_spend, tweak, B_spend, output_keys):
    """Returns [(k, xonly, d)] for outputs found among output_keys."""
    S = _point_mul(tweak, int.from_bytes(b_scan, "big"))
    found, k = [], 0
    while True:
        x, t = sp_output(S, k, B_spend)
        if x not in output_keys:
            return found
        found.append((k, x, _b32((int.from_bytes(b_spend, "big") + t) % SECP_N)))
        k += 1


# §9.1 Wallet keys and addresses
import hmac as _hmac

BECH32M_CONST = 0x2BC830A3
CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
HRP = {"mainnet": "rupx", "testnet": "trupx", "regtest": "rrupx"}


def _polymod(values):
    gen = [0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3]
    chk = 1
    for v in values:
        b = chk >> 25
        chk = (chk & 0x1FFFFFF) << 5 ^ v
        for i in range(5):
            chk ^= gen[i] if (b >> i) & 1 else 0
    return chk


def _hrp_expand(hrp):
    return [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp]


def bech32m_encode(hrp, data5):
    poly = _polymod(_hrp_expand(hrp) + data5 + [0] * 6) ^ BECH32M_CONST
    return hrp + "1" + "".join(CHARSET[d] for d in data5 + [(poly >> 5 * (5 - i)) & 31 for i in range(6)])


def bech32m_decode(s, max_len=1023):
    """Returns (hrp, data5) or raises Invalid."""
    if len(s) > max_len or any(ord(c) < 33 or ord(c) > 126 for c in s) or (s.lower() != s and s.upper() != s):
        raise Invalid("BAD_ADDRESS")
    s = s.lower()
    pos = s.rfind("1")
    if pos < 1 or pos + 7 > len(s):
        raise Invalid("BAD_ADDRESS")
    hrp, data = s[:pos], s[pos + 1:]
    if any(c not in CHARSET for c in data):
        raise Invalid("BAD_ADDRESS")
    d = [CHARSET.index(c) for c in data]
    if _polymod(_hrp_expand(hrp) + d) != BECH32M_CONST:
        raise Invalid("BAD_ADDRESS")
    return hrp, d[:-6]


def convertbits(data, frm, to, pad=True):
    acc = bits = 0
    out = []
    for v in data:
        acc = (acc << frm) | v
        bits += frm
        while bits >= to:
            bits -= to
            out.append((acc >> bits) & ((1 << to) - 1))
    if pad and bits:
        out.append((acc << (to - bits)) & ((1 << to) - 1))
    elif not pad and (bits >= frm or (acc << (to - bits)) & ((1 << to) - 1)):
        raise Invalid("BAD_ADDRESS")
    return out


def sp_address(net, B_scan33, B_spend33):
    return bech32m_encode(HRP[net], convertbits(b"\x00" + B_scan33 + B_spend33, 8, 5))


def bip32_master(seed):
    I = _hmac.new(b"Bitcoin seed", seed, hashlib.sha512).digest()
    return I[:32], I[32:]


def bip32_hardened(k, c, index):
    I = _hmac.new(c, b"\x00" + k + (index | 0x80000000).to_bytes(4, "big"), hashlib.sha512).digest()
    il = int.from_bytes(I[:32], "big")
    child = (il + int.from_bytes(k, "big")) % SECP_N
    assert il < SECP_N and child != 0
    return _b32(child), I[32:]


def derive(seed, path):
    k, c = bip32_master(seed)
    for i in path:
        k, c = bip32_hardened(k, c, i)
    return k


COIN_TYPE = 7865
PATH_SPEND = [352, COIN_TYPE, 0, 0, 0]
PATH_SCAN = [352, COIN_TYPE, 0, 1, 0]
PATH_MINING = [352, COIN_TYPE, 0, 2, 0]
PATH_ARRANGE = [352, COIN_TYPE, 0, 3, 0]  # §7.4: the key a wallet contributes to arrangements
PATH_SWAP = [352, COIN_TYPE, 0, 4]  # §7.2: swap key i is PATH_SWAP + [i]
PATH_DEPOSIT = [352, COIN_TYPE, 0, 5]  # §7.5: deposit key i is PATH_DEPOSIT + [i]


def bip39_wordlist(vendor_c):
    """English wordlist from vendored trezor-crypto bip39_english.c (data, not code)."""
    import re as _re
    words = _re.findall(r'"([a-z]+)"', open(vendor_c).read())
    assert len(words) == 2048
    return words


def bip39_mnemonic(entropy, words):
    bits = int.from_bytes(entropy, "big") << (len(entropy) // 4) | (sha256(entropy)[0] >> (8 - len(entropy) // 4))
    n = (len(entropy) * 8 + len(entropy) // 4) // 11
    return " ".join(words[(bits >> (11 * (n - 1 - i))) & 2047] for i in range(n))


def bip39_seed(mnemonic, passphrase=""):
    return hashlib.pbkdf2_hmac("sha512", mnemonic.encode(), ("mnemonic" + passphrase).encode(), 2048)


# §7.3 arrangement templates (wallet protocol). Numbers (CSV, locktime, 32) are data pushes of
# their minimal encoding; k is OP_k.
def tpl_multi(k, keys):
    assert 1 <= k <= len(keys) <= 16
    parts = [keys[0], "CHECKSIG"]
    for pk in keys[1:]:
        parts += [pk, "CHECKSIGADD"]
    return parts + [str(k), "NUMEQUAL"]


def tpl_joint(k, keys):
    return assemble(*tpl_multi(k, keys))


def tpl_inherit(owner, csv, k, heirs):
    return assemble("IF", owner, "CHECKSIG", "ELSE", num_encode(csv), "CHECKSEQUENCEVERIFY", "DROP",
                    *tpl_multi(k, heirs), "ENDIF")


def tpl_htlc(h, recipient, locktime, refund):
    return assemble("IF", "SIZE", num_encode(32), "EQUALVERIFY", "SHA256", h, "EQUALVERIFY", recipient, "CHECKSIG",
                    "ELSE", num_encode(locktime), "CHECKLOCKTIMEVERIFY", "DROP", refund, "CHECKSIG", "ENDIF")


def tpl_multi_items(keys, sigs):
    """Witness items for tpl_multi: one per key, last key first (the first key's slot ends on top)."""
    return [sigs.get(pk, b"") for pk in reversed(keys)]


# §7.4 key (version 1) and script (version 2) addresses
def key_address(net, xonly):
    return bech32m_encode(HRP[net], convertbits(b"\x01" + xonly, 8, 5))


def pq_address(net, pk):
    return bech32m_encode(HRP[net], convertbits(b"\x03" + pk, 8, 5))


def script_address(net, script):
    return bech32m_encode(HRP[net], convertbits(b"\x02" + script_hash(script), 8, 5))


# ---------------- §5.5 merge-mined proof of work (Monero formats, research.md R-2) ----------------
_KRC = [0x0000000000000001, 0x0000000000008082, 0x800000000000808A, 0x8000000080008000, 0x000000000000808B,
        0x0000000080000001, 0x8000000080008081, 0x8000000000008009, 0x000000000000008A, 0x0000000000000088,
        0x0000000080008009, 0x000000008000000A, 0x000000008000808B, 0x800000000000008B, 0x8000000000008089,
        0x8000000000008003, 0x8000000000008002, 0x8000000000000080, 0x000000000000800A, 0x800000008000000A,
        0x8000000080008081, 0x8000000000008080, 0x0000000080000001, 0x8000000080008008]
_KROT = [[0, 36, 3, 41, 18], [1, 44, 10, 45, 2], [62, 6, 43, 15, 61], [28, 55, 25, 21, 56], [27, 20, 39, 8, 14]]
_M64 = (1 << 64) - 1


def _rol(x, n):
    return ((x << n) | (x >> (64 - n))) & _M64 if n else x


def _keccak_f(a):
    for rc in _KRC:
        c = [a[x][0] ^ a[x][1] ^ a[x][2] ^ a[x][3] ^ a[x][4] for x in range(5)]
        d = [c[(x - 1) % 5] ^ _rol(c[(x + 1) % 5], 1) for x in range(5)]
        a = [[a[x][y] ^ d[x] for y in range(5)] for x in range(5)]
        b = [[0] * 5 for _ in range(5)]
        for x in range(5):
            for y in range(5):
                b[y][(2 * x + 3 * y) % 5] = _rol(a[x][y], _KROT[x][y])
        a = [[b[x][y] ^ ((~b[(x + 1) % 5][y]) & b[(x + 2) % 5][y]) for y in range(5)] for x in range(5)]
        a[0][0] ^= rc
    return a


def keccak256(m):
    """Original Keccak-256 (padding 0x01), Monero's cn_fast_hash."""
    rate = 136
    m = bytearray(m) + b"\x01"
    m += b"\x00" * (-len(m) % rate)
    m[-1] |= 0x80
    a = [[0] * 5 for _ in range(5)]
    for off in range(0, len(m), rate):
        for i in range(rate // 8):
            a[i % 5][i // 5] ^= int.from_bytes(m[off + 8 * i:off + 8 * i + 8], "little")
        a = _keccak_f(a)
    return b"".join(a[i % 5][i // 5].to_bytes(8, "little") for i in range(4))


def monero_tree_root(leaves):
    n = len(leaves)
    if n == 1:
        return leaves[0]
    cnt = 1
    while cnt * 2 <= n:
        cnt *= 2
    k = 2 * cnt - n
    level = list(leaves[:k]) + [keccak256(leaves[i] + leaves[i + 1]) for i in range(k, n, 2)]
    while len(level) > 1:
        level = [keccak256(level[i] + level[i + 1]) for i in range(0, len(level), 2)]
    return level[0]


def monero_tree_path(leaves, index):
    """§5.5 path for leaf `index` (the order root_from_path consumes it)."""
    n = len(leaves)
    if n == 1:
        return []
    cnt = 1
    while cnt * 2 <= n:
        cnt *= 2
    k = 2 * cnt - n
    path = []
    level = list(leaves[:k]) + [keccak256(leaves[i] + leaves[i + 1]) for i in range(k, n, 2)]
    if index < k:
        pos = index
    else:
        j = index - k
        path.append(leaves[k + (j ^ 1)])
        pos = k + j // 2
    while len(level) > 1:
        path.append(level[pos ^ 1])
        level = [keccak256(level[i] + level[i + 1]) for i in range(0, len(level), 2)]
        pos //= 2
    return path


def monero_root_from_path(x, index, n, path):
    """§5.5 Monero tree path; None if the path does not have exactly the right length."""
    if n < 1 or index >= n:
        return None
    if n == 1:
        return x if not path else None
    cnt = 1
    while cnt * 2 <= n:
        cnt *= 2
    k = 2 * cnt - n
    p = list(path)
    if index < k:
        pos, node = index, x
    else:
        if not p:
            return None
        sib = p.pop(0)
        node = keccak256(x + sib) if (index - k) % 2 == 0 else keccak256(sib + x)
        pos = k + (index - k) // 2
    while cnt > 1:
        if not p:
            return None
        sib = p.pop(0)
        node = keccak256(sib + node) if pos & 1 else keccak256(node + sib)
        pos //= 2
        cnt //= 2
    return node if not p else None


def mm_depth(chains, nonce):
    b = 1
    while (1 << b) < chains:
        b += 1
    return (b - 1) | ((chains - 1) << 3) | (nonce << (3 + b))


def mm_slot(chain_id, nonce, chains):
    if chains == 1:
        return 0
    return int.from_bytes(sha256(chain_id + nonce.to_bytes(4, "little") + b"m")[:4], "little") % chains


def monero_miner_tx(height, unlock, outs, extra):
    """outs: [(amount, key32, view_tag or None)]."""
    b = varint_encode(2) + varint_encode(unlock) + varint_encode(1) + b"\xff" + varint_encode(height) + varint_encode(len(outs))
    for amount, key, vt in outs:
        b += varint_encode(amount) + (b"\x03" + key + vt if vt is not None else b"\x02" + key)
    return b + varint_encode(len(extra)) + extra + b"\x00"


def monero_tx_id(miner_tx):
    return keccak256(keccak256(miner_tx[:-1]) + keccak256(b"\x00") + bytes(32))


def mm_tag(chains, nonce, root):
    d = varint_encode(mm_depth(chains, nonce))
    return b"\x03" + bytes([len(d) + 32]) + d + root


def auxpow_encode(monero_header, miner_tx, n_tx, tx_path, aux_path, seed):
    return (varint_encode(len(monero_header)) + monero_header + varint_encode(len(miner_tx)) + miner_tx
            + varint_encode(n_tx) + varint_encode(len(tx_path)) + b"".join(tx_path)
            + varint_encode(len(aux_path)) + b"".join(aux_path) + seed)


def _parse_miner_tx(tx):
    r = Reader(tx)
    if r.varint() != 2:
        raise Invalid("AUXPOW_FORMAT")
    r.varint()  # unlock time
    if r.varint() != 1 or r.u8() != 0xFF:
        raise Invalid("AUXPOW_FORMAT")
    r.varint()  # height
    n_out = r.varint()
    if n_out < 1:
        raise Invalid("AUXPOW_FORMAT")
    for _ in range(n_out):
        r.varint()
        t = r.u8()
        if t == 2:
            r.raw(32)
        elif t == 3:
            r.raw(33)
        else:
            raise Invalid("AUXPOW_FORMAT")
    extra = r.raw(r.varint())
    if r.u8() != 0 or r.remaining():
        raise Invalid("AUXPOW_FORMAT")
    return extra


def _mm_field(extra):
    r, tags = Reader(extra), []
    while r.remaining():
        t = r.u8()
        if t == 0x00:
            if any(r.raw(r.remaining())):
                raise Invalid("AUXPOW_TAG")
        elif t == 0x01:
            r.raw(32)
        elif t in (0x02, 0x03, 0xDE):
            body = r.raw(r.varint())
            if t == 0x03:
                tags.append(body)
        elif t == 0x04:
            r.raw(32 * r.varint())
        else:
            raise Invalid("AUXPOW_TAG")
    if len(tags) != 1:
        raise Invalid("AUXPOW_TAG")
    br = Reader(tags[0])
    depth = br.varint()
    root = br.raw(32)
    if br.remaining():
        raise Invalid("AUXPOW_TAG")
    b = (depth & 7) + 1
    chains = ((depth >> 3) & ((1 << b) - 1)) + 1
    nonce = depth >> (3 + b)
    if nonce >= 1 << 32:
        raise Invalid("AUXPOW_TAG")
    return chains, nonce, root


def _as(code, fn, *a):
    """Run a parsing step; any failure inside it is reported as `code`."""
    try:
        return fn(*a)
    except Invalid:
        raise Invalid(code)


def _parse_auxpow(auxpow):
    r = Reader(auxpow)
    hdr, tx, n_tx = r.bytes_(64), r.bytes_(2000), r.varint()
    n = r.varint()
    if n > 32:
        raise Invalid("TOO_MANY")
    tx_path = [r.raw(32) for _ in range(n)]
    m = r.varint()
    if m > 8:
        raise Invalid("TOO_MANY")
    aux_path = [r.raw(32) for _ in range(m)]
    seed = r.raw(32)
    if r.remaining() or n_tx < 1:
        raise Invalid("TRAILING_DATA")
    hr = Reader(hdr)
    hr.varint(), hr.varint(), hr.varint(), hr.raw(32), hr.raw(4)
    if hr.remaining():
        raise Invalid("TRAILING_DATA")
    return hdr, tx, n_tx, tx_path, aux_path, seed


def auxpow_check(aux_hash, chain_id, auxpow):
    """§5.5 steps 1-4. Returns (the Monero hashing blob that step 5 hashes with RandomX, seed)."""
    hdr, tx, n_tx, tx_path, aux_path, seed = _as("AUXPOW_FORMAT", _parse_auxpow, auxpow)
    extra = _as("AUXPOW_FORMAT", _parse_miner_tx, tx)
    chains, nonce, root = _as("AUXPOW_TAG", _mm_field, extra)
    if monero_root_from_path(aux_hash, mm_slot(chain_id, nonce, chains), chains, aux_path) != root:
        raise Invalid("AUXPOW_COMMIT")
    tx_root = monero_root_from_path(monero_tx_id(tx), 0, n_tx, tx_path)
    if tx_root is None:
        raise Invalid("AUXPOW_BRANCH")
    return hdr + tx_root + varint_encode(n_tx), seed


# SPEC.md §1.5: SLH-DSA-SHA2-128s (FIPS 205), clean-room reference. Names follow FIPS 205.
import hmac as _hmac
SLH_N, SLH_HP, SLH_D, SLH_A, SLH_K, SLH_W, SLH_LEN1, SLH_LEN = 16, 9, 7, 12, 14, 16, 32, 35
SLH_PK_LEN, SLH_SK_LEN, SLH_SIG_LEN = 32, 64, 7856
_WOTS_HASH, _WOTS_PK, _TREE, _FORS_TREE, _FORS_ROOTS, _WOTS_PRF, _FORS_PRF = range(7)


class _Adrs:
    def __init__(self):
        self.a = bytearray(32)

    def copy(self):
        c = _Adrs(); c.a = bytearray(self.a); return c

    def _set(self, off, v): self.a[off:off + 4] = v.to_bytes(4, "big")

    def layer(self, v): self._set(0, v)

    def tree(self, t): self.a[4:16] = t.to_bytes(12, "big")

    def type(self, t): self._set(16, t); self.a[20:32] = bytes(12)

    def keypair(self, v): self._set(20, v)

    def get_keypair(self): return int.from_bytes(self.a[20:24], "big")

    def chain(self, v): self._set(24, v)      # also tree height

    def hash(self, v): self._set(28, v)       # also tree index

    def get_index(self): return int.from_bytes(self.a[28:32], "big")

    def compressed(self):
        return bytes([self.a[3]]) + bytes(self.a[8:16]) + bytes([self.a[19]]) + bytes(self.a[20:32])


def _th(pk_seed, adrs, m):  # F, H, T_l and PRF for SHA2 category 1
    return sha256(pk_seed + bytes(64 - SLH_N) + adrs.compressed() + m)[:SLH_N]


def _base_2b(x, b, out_len):
    i, bits, total, out = 0, 0, 0, []
    for _ in range(out_len):
        while bits < b:
            total = (total << 8) | x[i]; i += 1; bits += 8
        bits -= b
        out.append((total >> bits) & ((1 << b) - 1))
    return out


def _chain(x, i, s, pk_seed, adrs):
    for j in range(i, i + s):
        adrs.hash(j); x = _th(pk_seed, adrs, x)
    return x


def _wots_digits(m):
    msg = _base_2b(m, 4, SLH_LEN1)
    csum = sum(SLH_W - 1 - v for v in msg) << 4
    return msg + _base_2b(csum.to_bytes(2, "big"), 4, 3)


def _wots_sk(sk_seed, pk_seed, adrs, i):
    s = adrs.copy(); s.type(_WOTS_PRF); s.keypair(adrs.get_keypair()); s.chain(i)
    return _th(pk_seed, s, sk_seed)


def _wots_pk(parts, pk_seed, adrs):
    p = adrs.copy(); p.type(_WOTS_PK); p.keypair(adrs.get_keypair())
    return _th(pk_seed, p, b"".join(parts))


def _wots_pkgen(sk_seed, pk_seed, adrs):
    tmp = []
    for i in range(SLH_LEN):
        sk = _wots_sk(sk_seed, pk_seed, adrs, i)
        adrs.chain(i); tmp.append(_chain(sk, 0, SLH_W - 1, pk_seed, adrs))
    return _wots_pk(tmp, pk_seed, adrs)


def _wots_sign(m, sk_seed, pk_seed, adrs):
    sig = []
    for i, v in enumerate(_wots_digits(m)):
        sk = _wots_sk(sk_seed, pk_seed, adrs, i)
        adrs.chain(i); sig.append(_chain(sk, 0, v, pk_seed, adrs))
    return b"".join(sig)


def _wots_pk_from_sig(sig, m, pk_seed, adrs):
    tmp = []
    for i, v in enumerate(_wots_digits(m)):
        adrs.chain(i); tmp.append(_chain(sig[i * SLH_N:(i + 1) * SLH_N], v, SLH_W - 1 - v, pk_seed, adrs))
    return _wots_pk(tmp, pk_seed, adrs)


def _xmss_node(sk_seed, i, z, pk_seed, adrs):
    if z == 0:
        adrs.type(_WOTS_HASH); adrs.keypair(i)
        return _wots_pkgen(sk_seed, pk_seed, adrs)
    l = _xmss_node(sk_seed, 2 * i, z - 1, pk_seed, adrs)
    r = _xmss_node(sk_seed, 2 * i + 1, z - 1, pk_seed, adrs)
    adrs.type(_TREE); adrs.chain(z); adrs.hash(i)
    return _th(pk_seed, adrs, l + r)


def _xmss_sign(m, sk_seed, idx, pk_seed, adrs):
    auth = b"".join(_xmss_node(sk_seed, (idx >> j) ^ 1, j, pk_seed, adrs) for j in range(SLH_HP))
    adrs.type(_WOTS_HASH); adrs.keypair(idx)
    return _wots_sign(m, sk_seed, pk_seed, adrs) + auth


def _xmss_pk_from_sig(idx, sig, m, pk_seed, adrs):
    adrs.type(_WOTS_HASH); adrs.keypair(idx)
    node = _wots_pk_from_sig(sig[:SLH_LEN * SLH_N], m, pk_seed, adrs)
    auth = sig[SLH_LEN * SLH_N:]
    adrs.type(_TREE); adrs.hash(idx)
    for k in range(SLH_HP):
        adrs.chain(k + 1)
        a = auth[k * SLH_N:(k + 1) * SLH_N]
        if (idx >> k) & 1 == 0:
            adrs.hash(adrs.get_index() // 2); node = _th(pk_seed, adrs, node + a)
        else:
            adrs.hash((adrs.get_index() - 1) // 2); node = _th(pk_seed, adrs, a + node)
    return node


_XMSS_SIG = (SLH_LEN + SLH_HP) * SLH_N


def _ht_sign(m, sk_seed, pk_seed, tree, leaf):
    adrs = _Adrs(); adrs.tree(tree)
    sig = _xmss_sign(m, sk_seed, leaf, pk_seed, adrs)
    root = _xmss_pk_from_sig(leaf, sig, m, pk_seed, adrs)
    for j in range(1, SLH_D):
        leaf = tree & ((1 << SLH_HP) - 1); tree >>= SLH_HP
        adrs.layer(j); adrs.tree(tree)
        s = _xmss_sign(root, sk_seed, leaf, pk_seed, adrs)
        sig += s
        if j < SLH_D - 1:
            root = _xmss_pk_from_sig(leaf, s, root, pk_seed, adrs)
    return sig


def _ht_verify(m, sig, pk_seed, tree, leaf, root):
    adrs = _Adrs(); adrs.tree(tree)
    node = _xmss_pk_from_sig(leaf, sig[:_XMSS_SIG], m, pk_seed, adrs)
    for j in range(1, SLH_D):
        leaf = tree & ((1 << SLH_HP) - 1); tree >>= SLH_HP
        adrs.layer(j); adrs.tree(tree)
        node = _xmss_pk_from_sig(leaf, sig[j * _XMSS_SIG:(j + 1) * _XMSS_SIG], node, pk_seed, adrs)
    return node == root


def _fors_sk(sk_seed, pk_seed, adrs, idx):
    s = adrs.copy(); s.type(_FORS_PRF); s.keypair(adrs.get_keypair()); s.hash(idx)
    return _th(pk_seed, s, sk_seed)


def _fors_node(sk_seed, i, z, pk_seed, adrs):
    if z == 0:
        sk = _fors_sk(sk_seed, pk_seed, adrs, i)
        adrs.chain(0); adrs.hash(i)
        return _th(pk_seed, adrs, sk)
    l = _fors_node(sk_seed, 2 * i, z - 1, pk_seed, adrs)
    r = _fors_node(sk_seed, 2 * i + 1, z - 1, pk_seed, adrs)
    adrs.chain(z); adrs.hash(i)
    return _th(pk_seed, adrs, l + r)


def _fors_sign(md, sk_seed, pk_seed, adrs):
    sig = b""
    for i, v in enumerate(_base_2b(md, SLH_A, SLH_K)):
        sig += _fors_sk(sk_seed, pk_seed, adrs, (i << SLH_A) + v)
        for j in range(SLH_A):
            sig += _fors_node(sk_seed, (i << (SLH_A - j)) + ((v >> j) ^ 1), j, pk_seed, adrs)
    return sig


def _fors_pk_from_sig(sig, md, pk_seed, adrs):
    roots = b""
    step = (SLH_A + 1) * SLH_N
    for i, v in enumerate(_base_2b(md, SLH_A, SLH_K)):
        part = sig[i * step:(i + 1) * step]
        adrs.chain(0); adrs.hash((i << SLH_A) + v)
        node = _th(pk_seed, adrs, part[:SLH_N])
        for j in range(SLH_A):
            a = part[SLH_N * (j + 1):SLH_N * (j + 2)]
            adrs.chain(j + 1)
            if (v >> j) & 1 == 0:
                adrs.hash(adrs.get_index() // 2); node = _th(pk_seed, adrs, node + a)
            else:
                adrs.hash((adrs.get_index() - 1) // 2); node = _th(pk_seed, adrs, a + node)
        roots += node
    p = adrs.copy(); p.type(_FORS_ROOTS); p.keypair(adrs.get_keypair())
    return _th(pk_seed, p, roots)


def _h_msg(R, pk_seed, pk_root, m):
    inner = sha256(R + pk_seed + pk_root + m)
    return sha256(R + pk_seed + inner + bytes(4))[:30]  # MGF1-SHA-256, one block covers m = 30


def _split(dg):
    md = dg[:21]
    tree = int.from_bytes(dg[21:28], "big") & ((1 << 54) - 1)
    leaf = int.from_bytes(dg[28:30], "big") & ((1 << SLH_HP) - 1)
    return md, tree, leaf


def slh_keygen(seed48):
    sk_seed, sk_prf, pk_seed = seed48[:16], seed48[16:32], seed48[32:48]
    adrs = _Adrs(); adrs.layer(SLH_D - 1)
    root = _xmss_node(sk_seed, 0, SLH_HP, pk_seed, adrs)
    return pk_seed + root, sk_seed + sk_prf + pk_seed + root


def _m_prime(msg, ctx, internal):
    if internal:
        return msg
    assert len(ctx) <= 255
    return bytes([0, len(ctx)]) + ctx + msg


def slh_sign(sk, msg, ctx=b"", internal=False, addrnd=None):
    sk_seed, sk_prf, pk_seed, pk_root = sk[:16], sk[16:32], sk[32:48], sk[48:64]
    m = _m_prime(msg, ctx, internal)
    opt = addrnd if addrnd is not None else pk_seed
    R = _hmac.new(sk_prf, opt + m, "sha256").digest()[:SLH_N]
    md, tree, leaf = _split(_h_msg(R, pk_seed, pk_root, m))
    adrs = _Adrs(); adrs.tree(tree); adrs.type(_FORS_TREE); adrs.keypair(leaf)
    sig_fors = _fors_sign(md, sk_seed, pk_seed, adrs)
    pk_fors = _fors_pk_from_sig(sig_fors, md, pk_seed, adrs)
    return R + sig_fors + _ht_sign(pk_fors, sk_seed, pk_seed, tree, leaf)


def slh_verify(pk, msg, sig, ctx=b"", internal=False):
    if len(pk) != SLH_PK_LEN or len(sig) != SLH_SIG_LEN or (not internal and len(ctx) > 255):
        return False
    pk_seed, pk_root = pk[:16], pk[16:]
    m = _m_prime(msg, ctx, internal)
    R, sig_fors, sig_ht = sig[:SLH_N], sig[SLH_N:SLH_N + 2912], sig[SLH_N + 2912:]
    md, tree, leaf = _split(_h_msg(R, pk_seed, pk_root, m))
    adrs = _Adrs(); adrs.tree(tree); adrs.type(_FORS_TREE); adrs.keypair(leaf)
    pk_fors = _fors_pk_from_sig(sig_fors, md, pk_seed, adrs)
    return _ht_verify(pk_fors, sig_ht, pk_seed, tree, leaf, pk_root)


def pq_key(seed, i):
    ib = i.to_bytes(4, "little")
    seed48 = (tagged_hash("RUPX/pq-key", seed + ib) + tagged_hash("RUPX/pq-key2", seed + ib))[:48]
    return slh_keygen(seed48)
