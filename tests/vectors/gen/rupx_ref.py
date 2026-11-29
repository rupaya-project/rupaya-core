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
