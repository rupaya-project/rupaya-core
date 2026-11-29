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
PAY_KEY, PAY_SCRIPT, NULL_DATA = 0, 1, 2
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
        if typ in (PAY_KEY, PAY_SCRIPT):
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
