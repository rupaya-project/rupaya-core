"""Extract official BIP39 and BIP173/BIP350 vectors from vendored trezor-crypto test sources.

Usage: python3 -I extract_trezor.py <vendor/trezor-crypto> <tests/vectors>
Writes bip39.hex (entropy | mnemonic utf-8 || seed with passphrase "TREZOR") and
bech32m.hex (string | 01 if it is a valid bech32m checksum under the 90-char rule, else ERR).
"""
import os
import re
import sys


def c_strings(block):
    """Concatenate adjacent C string literals in block, decoding escapes, per array element."""
    items, cur = [], None
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"|(,)|(\})', block):
        if m.group(1) is not None:
            s = m.group(1).encode("latin-1").decode("unicode_escape").encode("latin-1")
            cur = (cur or b"") + s
        elif cur is not None:
            items.append(cur)
            cur = None
    return items


def main(vendor, out):
    src = open(os.path.join(vendor, "tests", "test_check.c"), encoding="latin-1").read()
    start = src.index("START_TEST(test_mnemonic)")
    arr = src[src.index("{", src.index("vectors[]", start)):src.index("0,", src.index("vectors[]", start))]
    strs = c_strings(arr)
    lines = ["# BIP39 (official, from vendored trezor-crypto tests): name | entropy | mnemonic utf-8 || seed[64] (passphrase TREZOR)"]
    for i in range(0, len(strs) - 2, 3):
        ent, mn, seed = strs[i].decode(), strs[i + 1], strs[i + 2].decode()
        lines.append(f"bip39_{i // 3} | {ent} | {mn.hex()}{seed}")
    open(os.path.join(out, "bip39.hex"), "w").write("\n".join(lines) + "\n")

    seg = open(os.path.join(vendor, "tests", "test_check_segwit.h"), encoding="latin-1").read()
    block = seg[seg.index("checksum_vectors[] = {"):seg.index("};", seg.index("checksum_vectors[] = {"))]
    lines = ["# bech32 checksum vectors (BIP173/BIP350, from vendored trezor-crypto): name | string | 01 if valid bech32m else ERR:BAD_ADDRESS"]
    for i, m in enumerate(re.finditer(r'\{((?:\s*"(?:[^"\\]|\\.)*"\s*)+),\s*(BECH32_ENCODING_\w+)\}', block)):
        s = c_strings(m.group(1) + ",")[0]
        ok = m.group(2) == "BECH32_ENCODING_BECH32M"
        lines.append(f"bech32_{i} | {s.hex()} | {'01' if ok else 'ERR:BAD_ADDRESS'}")
    open(os.path.join(out, "bech32m.hex"), "w").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
