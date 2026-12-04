"""Extract NIST ACVP SLH-DSA-SHA2-128s cases the C API runs (keygen; pure, empty-context verify).
Usage: python3 -I extract_acvp_slhdsa.py <dir with keyGen.json sigVer.json> > ../slhdsa_nist.hex"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rupx_ref as R

PS = "SLH-DSA-SHA2-128s"


def main(d):
    out = []
    for g in json.load(open(os.path.join(d, "keyGen.json")))["testGroups"]:
        if g.get("parameterSet") != PS:
            continue
        for t in g["tests"]:
            out.append(f"acvp_kg_{t['tcId']} | {(t['skSeed'] + t['skPrf'] + t['pkSeed']).lower()} | {(t['pk'] + t['sk']).lower()}")
    for g in json.load(open(os.path.join(d, "sigVer.json")))["testGroups"]:
        if g.get("parameterSet") != PS or g.get("preHash", "pure") != "pure" or g.get("signatureInterface") == "internal":
            continue
        for t in g["tests"]:
            if t.get("context", ""):
                continue
            msg, sig = bytes.fromhex(t["message"]), bytes.fromhex(t["signature"])
            if len(sig) != R.SLH_SIG_LEN:
                continue  # wrong-length signatures are rejected by the caller (§2.7), not the library
            exp = "01" if t["testPassed"] else "ERR:INVALID_SIG"
            out.append(f"acvp_sv_{t['tcId']} | {t['pk'].lower()}{R.varint_encode(len(msg)).hex()}{msg.hex()}{sig.hex()} | {exp}")
    print("# NIST ACVP SLH-DSA-SHA2-128s (FIPS 205), extracted by gen/extract_acvp_slhdsa.py")
    print("# keygen: name | SK.seed SK.prf PK.seed | pk[32] sk[64]")
    print("# verify: name | pk[32] varint(len) msg sig[7856] | 01 or ERR:INVALID_SIG")
    print("\n".join(out))


if __name__ == "__main__":
    main(sys.argv[1])
