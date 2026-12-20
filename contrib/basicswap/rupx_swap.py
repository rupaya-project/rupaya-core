# Rupaya (RUPX) hash-locked swaps in Python, for a BasicSwap coin module.
#
# Written from SPEC.md alone, standard library only. Signing is passed in as sign(sighash32, seckey32)
# -> 64-byte BIP340 signature, so BasicSwap can use coincurve (PrivateKey(sk).sign_schnorr(msg)).
# Proved against a real node by tests/integration/test_swap_python.sh. Interface: docs/basicswap.md.

import hashlib
import json
import socket

PAY_KEY, PAY_SCRIPT, NULL_DATA, PAY_PQ = 0, 1, 2, 3
HRP = {"mainnet": "rupx", "testnet": "trupx", "regtest": "rrupx"}
RELAY_FEERATE = 10  # paisa per byte (rupxd estimatefee)
PATH_CLAIM, PATH_REFUND = "claim", "refund"


def sha256(m: bytes) -> bytes:
    return hashlib.sha256(m).digest()


def tagged_hash(tag: str, m: bytes) -> bytes:  # §1.4
    t = sha256(tag.encode())
    return sha256(t + t + m)


def varint(n: int) -> bytes:  # §1.2 unsigned LEB128
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


class Reader:
    def __init__(self, buf: bytes):
        self.buf, self.pos = buf, 0

    def raw(self, n: int) -> bytes:
        if self.pos + n > len(self.buf):
            raise ValueError("TRUNCATED")
        b = self.buf[self.pos:self.pos + n]
        self.pos += n
        return b

    def varint(self) -> int:
        n = shift = 0
        for i in range(10):
            b = self.raw(1)[0]
            n |= (b & 0x7F) << shift
            if not b & 0x80:
                if i and b == 0:
                    raise ValueError("NONMINIMAL")
                if n >= 1 << 64:
                    raise ValueError("OVERFLOW")
                return n
            shift += 7
        raise ValueError("OVERFLOW")

    def bytes_(self, cap: int) -> bytes:
        n = self.varint()
        if n > cap:
            raise ValueError("TOO_LONG")
        return self.raw(n)


# --- §2 transactions: {"version", "inputs": [(txid, index, sequence)], "outputs": [(amount, type, payload)],
#     "locktime", "witnesses": [[item, ...] per input]} ---

def _ser_output(o) -> bytes:
    amount, typ, payload = o
    return varint(amount) + bytes([typ]) + (varint(len(payload)) + payload if typ == NULL_DATA else payload)


def ser_base(tx) -> bytes:
    out = varint(tx["version"]) + varint(len(tx["inputs"]))
    for prev, index, seq in tx["inputs"]:
        out += prev + varint(index) + varint(seq)
    out += varint(len(tx["outputs"])) + b"".join(_ser_output(o) for o in tx["outputs"])
    return out + varint(tx["locktime"])


def ser_full(tx) -> bytes:
    out = ser_base(tx)
    for items in tx["witnesses"]:
        out += varint(len(items)) + b"".join(varint(len(i)) + i for i in items)
    return out


def parse_tx(buf: bytes):
    r = Reader(buf)
    tx = {"version": r.varint(), "inputs": [], "outputs": [], "witnesses": []}
    for _ in range(r.varint()):
        tx["inputs"].append((r.raw(32), r.varint(), r.varint()))
    for _ in range(r.varint()):
        amount, typ = r.varint(), r.raw(1)[0]
        if typ in (PAY_KEY, PAY_SCRIPT, PAY_PQ):
            payload = r.raw(32)
        elif typ == NULL_DATA:
            payload = r.bytes_(80)
        else:
            raise ValueError("OUTPUT_TYPE")
        tx["outputs"].append((amount, typ, payload))
    tx["locktime"] = r.varint()
    for _ in tx["inputs"]:
        tx["witnesses"].append([r.bytes_(10000) for _ in range(r.varint())])
    if r.pos != len(buf) or not tx["inputs"] or not tx["outputs"]:
        raise ValueError("bad transaction")
    return tx


def txid(tx) -> bytes:  # §2.3; shown in hex as these bytes, in order (no reversal)
    return tagged_hash("RUPX/tx", ser_base(tx))


def sighash(tx, spent, index: int) -> bytes:  # §2.6; spent = [(amount, type, payload)] per input
    return tagged_hash("RUPX/sig", b"\x00" + ser_base(tx) + b"".join(_ser_output(o) for o in spent) + varint(index))


# --- §3.4 numbers, §7.3 the HTLC template ---

def num_encode(n: int) -> bytes:
    if n == 0:
        return b""
    neg, m, out = n < 0, abs(n), bytearray()
    while m:
        out.append(m & 0xFF)
        m >>= 8
    if out[-1] & 0x80:
        out.append(0x80 if neg else 0)
    elif neg:
        out[-1] |= 0x80
    return bytes(out)


def _push(b: bytes) -> bytes:
    assert len(b) <= 0x4B
    return bytes([len(b)]) + b


OP_IF, OP_ELSE, OP_ENDIF, OP_DROP, OP_SIZE, OP_EQUALVERIFY = 0x63, 0x67, 0x68, 0x75, 0x82, 0x88
OP_SHA256, OP_CHECKSIG, OP_CLTV = 0xA8, 0xAC, 0xB1


def htlc_script(secret_hash: bytes, recipient: bytes, locktime: int, refund: bytes) -> bytes:
    """IF SIZE 32 EQUALVERIFY SHA256 <h> EQUALVERIFY <recipient> CHECKSIG
       ELSE <locktime> CHECKLOCKTIMEVERIFY DROP <refund> CHECKSIG ENDIF (keys x-only, 32 bytes)."""
    if len(secret_hash) != 32 or len(recipient) != 32 or len(refund) != 32 or not 0 < locktime < 1 << 32:
        raise ValueError("bad HTLC parameters")
    return (bytes([OP_IF, OP_SIZE]) + _push(num_encode(32)) + bytes([OP_EQUALVERIFY, OP_SHA256]) + _push(secret_hash) +
            bytes([OP_EQUALVERIFY]) + _push(recipient) + bytes([OP_CHECKSIG, OP_ELSE]) + _push(num_encode(locktime)) +
            bytes([OP_CLTV, OP_DROP]) + _push(refund) + bytes([OP_CHECKSIG, OP_ENDIF]))


def parse_htlc(script: bytes):
    """(secret_hash, recipient, locktime, refund), or None unless the script is exactly the template."""
    try:
        h, recipient = script[7:39], script[41:73]
        n = script[75]
        locktime = int.from_bytes(script[76:76 + n], "little")
        refund = script[76 + n + 3:76 + n + 35]
        if htlc_script(h, recipient, locktime, refund) == script:
            return h, recipient, locktime, refund
    except (IndexError, ValueError):
        pass
    return None


def script_hash(script: bytes) -> bytes:  # the PAY_SCRIPT payload, and the arrangement id
    return tagged_hash("RUPX/script", script)


# --- §7.4 addresses (bech32m) ---

def _polymod(values):
    gen, chk = [0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3], 1
    for v in values:
        b = chk >> 25
        chk = (chk & 0x1FFFFFF) << 5 ^ v
        for i in range(5):
            chk ^= gen[i] if (b >> i) & 1 else 0
    return chk


def _bech32m(hrp: str, data: bytes) -> str:
    acc = bits = 0
    d5 = []
    for v in data:
        acc, bits = acc << 8 | v, bits + 8
        while bits >= 5:
            bits -= 5
            d5.append(acc >> bits & 31)
    if bits:
        d5.append(acc << (5 - bits) & 31)
    hx = [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp]
    pm = _polymod(hx + d5 + [0] * 6) ^ 0x2BC830A3
    chars = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
    return hrp + "1" + "".join(chars[d] for d in d5 + [pm >> 5 * (5 - i) & 31 for i in range(6)])


def key_address(net: str, xonly: bytes) -> str:
    return _bech32m(HRP[net], b"\x01" + xonly)


def script_address(net: str, script: bytes) -> str:
    return _bech32m(HRP[net], b"\x02" + script_hash(script))


# --- spending a lock ---

def spend_htlc(lock_txid: bytes, vout: int, amount: int, script: bytes, path: str, dest_key: bytes, seckey: bytes,
               sign, preimage: bytes = b"", feerate: int = RELAY_FEERATE) -> bytes:
    """The whole lock to dest_key (PAY_KEY), by claim (with the preimage) or refund (after the lock height).
    Returns the signed transaction, ready for sendrawtransaction."""
    parsed = parse_htlc(script)
    if not parsed:
        raise ValueError("not an HTLC")
    h, _, locktime, _ = parsed
    if path == PATH_CLAIM and (len(preimage) != 32 or sha256(preimage) != h):
        raise ValueError("wrong preimage")
    tx = {"version": 1, "inputs": [(lock_txid, vout, 0)], "outputs": [(0, PAY_KEY, dest_key)],
          "locktime": locktime if path == PATH_REFUND else 0, "witnesses": [[]]}
    dummy = [b"\x00" * 64, preimage, b"\x01", script] if path == PATH_CLAIM else [b"\x00" * 64, b"", script]
    tx["witnesses"] = [dummy]
    fee = (len(ser_full(tx)) + 9) * feerate  # +9: the amount varint grows from 1 byte
    if amount <= fee:
        raise ValueError("amount does not cover the fee")
    tx["outputs"] = [(amount - fee, PAY_KEY, dest_key)]
    sig = sign(sighash(tx, [(amount, PAY_SCRIPT, script_hash(script))], 0), seckey)
    tx["witnesses"] = [[sig] + dummy[1:]]
    return ser_full(tx)


def find_preimage(witness_hex, secret_hash: bytes):
    """The secret from a spend's witness (rupxd findoutputs spent_by.witness), or None (a refund)."""
    for item in witness_hex:
        b = bytes.fromhex(item)
        if len(b) == 32 and sha256(b) == secret_hash:
            return b
    return None


# --- rupxd RPC (Unix socket, one JSON array of strings per connection) ---

def rpc(sock_path: str, *args, timeout: float = 60):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(timeout)
    try:
        s.connect(sock_path)
        s.sendall(json.dumps([str(a) for a in args]).encode() + b"\n")
        data = b""
        while True:  # rupxd closes the connection after its one reply
            chunk = s.recv(65536)
            if not chunk:
                break
            data += chunk
    finally:
        s.close()
    reply = json.loads(data)
    if "error" in reply:
        raise RuntimeError(f"rupxd {args[0]}: {reply['error']}")
    return reply["result"]
