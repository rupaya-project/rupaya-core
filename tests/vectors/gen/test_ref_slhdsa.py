"""Check rupx_ref's SLH-DSA against every NIST ACVP SHA2-128s case we implement
(external/pure and internal interfaces; HashSLH-DSA is not implemented).
Usage: python3 -I test_ref_slhdsa.py <dir with keyGen.json sigGen.json sigVer.json>"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rupx_ref as R

PS = "SLH-DSA-SHA2-128s"


def groups(path):
    for g in json.load(open(path))["testGroups"]:
        if g.get("parameterSet") != PS:
            continue
        internal = g.get("signatureInterface") == "internal"
        if not internal and g.get("preHash", "pure") != "pure":
            continue  # HashSLH-DSA: out of scope
        yield g, internal


def main(d):
    n = 0
    for g in json.load(open(os.path.join(d, "keyGen.json")))["testGroups"]:
        if g.get("parameterSet") != PS:
            continue
        for t in g["tests"]:
            seed = bytes.fromhex(t["skSeed"] + t["skPrf"] + t["pkSeed"])
            pk, sk = R.slh_keygen(seed)
            assert pk.hex().upper() == t["pk"].upper() and sk.hex().upper() == t["sk"].upper(), t["tcId"]
            n += 1
    for g, internal in groups(os.path.join(d, "sigGen.json")):
        for t in g["tests"]:
            addrnd = None if g["deterministic"] else bytes.fromhex(t["additionalRandomness"])
            sig = R.slh_sign(bytes.fromhex(t["sk"]), bytes.fromhex(t["message"]),
                             bytes.fromhex(t.get("context", "")), internal=internal, addrnd=addrnd)
            assert sig.hex().upper() == t["signature"].upper(), ("sigGen", t["tcId"])
            n += 1
    for g, internal in groups(os.path.join(d, "sigVer.json")):
        for t in g["tests"]:
            ok = R.slh_verify(bytes.fromhex(t["pk"]), bytes.fromhex(t["message"]), bytes.fromhex(t["signature"]),
                              bytes.fromhex(t.get("context", "")), internal=internal)
            assert ok == t["testPassed"], ("sigVer", t["tcId"])
            n += 1
    print(f"ACVP {PS}: {n} cases pass")
    assert n > 0


if __name__ == "__main__":
    main(sys.argv[1])
