"""Extract the official BIP340 test vectors embedded in the vendored libsecp256k1 tests.

Usage: python3 -I extract_bip340.py <path to vendor/secp256k1/src/modules/schnorrsig/tests_impl.h>
Prints vector lines: name | pk||msg||sig | 01 (valid) or ERR:INVALID_SIG
Signing vectors additionally print: name_sign | sk||aux||msg | sig
"""
import re
import sys


def main(path):
    src = open(path).read()
    start = src.index("static void test_schnorrsig_bip_vectors(void)")
    body = src[start:]
    body = body[: body.index("\n}\n") + 2]
    arrays = {}
    n = 0
    out = []
    pattern = re.compile(
        r"(?:const\s+)?unsigned char (\w+)\[\d*\]\s*=\s*\{([^}]*)\};"
        r"|test_schnorrsig_bip_vectors_check_(signing|verify)\((.*?)\);"
    )
    for m in pattern.finditer(body):
        if m.group(1):
            vals = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(2))]
            arrays[m.group(1)] = bytes(vals)
            continue
        kind = m.group(3)
        args = [a.strip() for a in m.group(4).split(",")]
        msg_arg = args[3] if kind == "signing" else args[1]
        if msg_arg == "NULL" or len(arrays[msg_arg]) != 32:
            if kind == "verify":
                n += 1
            continue  # RUPX signs 32-byte messages only (SPEC.md §1.5)
        if kind == "signing":
            sk, pk, aux, msg = (arrays[a] for a in (args[0], args[1], args[2], args[3]))
            sig = arrays[args[5]]
            out.append(f"bip340_{n}_sign | {(sk + aux + msg).hex()} | {sig.hex()}")
        else:
            pk, msg, sig = arrays[args[0]], arrays[args[1]], arrays[args[3]]
            ok = args[4] == "1"
            if len(msg) != 32:
                continue  # RUPX signs 32-byte messages only (SPEC.md §1.5)
            expected = "01" if ok else "ERR:INVALID_SIG"
            out.append(f"bip340_{n}_verify | {(pk + msg + sig).hex()} | {expected}")
            n += 1
    print("# Official BIP340 vectors, extracted from vendored libsecp256k1 by gen/extract_bip340.py")
    print("# sign:   name | sk[32] aux[32] msg[32] | sig[64]")
    print("# verify: name | pk[32] msg[32] sig[64] | 01 or ERR:INVALID_SIG")
    print("\n".join(out))


if __name__ == "__main__":
    main(sys.argv[1])
