# Post-quantum savings Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Before genesis, add SLH-DSA-SHA2-128s as a new `PAY_PQ` output type, a post-quantum savings pocket in the wallet, and hash-based release signing.

**Architecture:** A clean-room FIPS 205 implementation in `lib/rupx-crypto/slhdsa.c` (no heap, no I/O) is checked against NIST ACVP vectors through the Python reference. Consensus gains output type `0x03` (payload = 32-byte SLH-DSA key, witness = one 7,856-byte signature over the existing `sighash_i`) with no change to the script engine. The wallet derives post-quantum keys from the same 24 words and keeps them in a separate "savings" pocket.

**Tech Stack:** C99, CMake/CTest, Python 3 (reference and vector generator), Bash integration tests, libFuzzer, QEMU MCU jobs.

**Spec:** `docs/superpowers/specs/2026-12-05-post-quantum-savings-design.md` (read it first; `SPEC.md` is law).

## Global Constraints

- Algorithm: SLH-DSA-SHA2-128s only (n = 16, h = 63, d = 7, h′ = 9, a = 12, k = 14, lg w = 4, m = 30); **pure** mode, **empty context**; deterministic signing (`opt_rand` = PK.seed).
- Sizes: public key 32 bytes, secret key 64 bytes (SK.seed ‖ SK.prf ‖ PK.seed ‖ PK.root), signature 7,856 bytes.
- `PAY_PQ` = output type `0x03`; address version 3 = bech32m(hrp, `0x03 || key[32]`).
- No new limits: witness item ≤ 10,000 bytes, block ≤ 1,000,000 bytes, opcode list unchanged.
- Consensus code (`rupx-crypto`, `rupx-core`): no heap, no I/O, no clock, no randomness (`check_constitution.py` B1); must build for the MCU presets.
- Test-first: SPEC text and vectors before code; each vector file named in SPEC and its count pinned in a test (`spec_coverage`).
- Commit only after normal, ASan and UBSan builds pass all tests (`cmake --build build && ctest --test-dir build -j6`, same for `build-asan`, `build-ubsan`).
- Downloads need the user's explicit approval (NIST ACVP JSON in Task 1).
- Never write into `tests/fuzz/corpus/` from a fuzz run; restore with `git clean -fq tests/fuzz/corpus`.
- Unix socket paths must stay under 104 characters: scratch dirs come from `mktemp -d "${TMPDIR:-/tmp}/x.XXXX"`.

## File map

| File | Change | Responsibility |
|---|---|---|
| `SPEC.md` | modify §1.5, §2.1, §2.6, §2.7, §7.4; add §9.5 | the law |
| `tests/vectors/gen/extract_acvp_slhdsa.py` | create | pull SHA2-128s cases from NIST ACVP JSON |
| `tests/vectors/slhdsa_nist.hex` | create (generated, committed) | NIST cases the C code can run |
| `tests/vectors/gen/rupx_ref.py` | modify | SLH-DSA reference; `PAY_PQ` parse/validate; PQ key derivation |
| `tests/vectors/gen/test_ref_slhdsa.py` | create | runs the Python reference against every ACVP SHA2-128s case |
| `tests/vectors/gen/gen_vectors.py` | modify | `slhdsa.hex`, PQ cases in `tx.hex`/`tx_validate.hex`, `pq_keys.hex`, v3 addresses |
| `lib/rupx-crypto/include/rupx/slhdsa.h`, `lib/rupx-crypto/slhdsa.c` | create | keygen, sign, verify |
| `lib/rupx-crypto/CMakeLists.txt` | modify | add `slhdsa.c` |
| `tests/unit/test_slhdsa.c`, `tests/CMakeLists.txt` | create/modify | library tests |
| `tests/fuzz/fuzz_slhdsa.c`, `tests/fuzz/CMakeLists.txt`, `tests/docs/check_constitution.py` | create/modify | fuzz harness, E1 list |
| `tests/mcu/vectors.cmake`, `tests/mcu/checks.c` | modify | run `slhdsa.hex` verify cases on devices |
| `tests/bench/bench_device.c` | modify | sign/verify timings |
| `lib/rupx-core/include/rupx/tx.h`, `tx.c`, `block.c`, `tx_validate.c` | modify | `PAY_PQ` |
| `src/rupx-cli/keys.{h,c}` | modify | v3 addresses, PQ key derivation, `RUPX_DEST_PQ` |
| `src/rupx-cli/wallet.h`, `walletdb.c`, `scan.c`, `send.{h,c}`, `wallet_cmd.c` | modify | savings pocket |
| `tests/unit/test_walletdb.c`, `tests/integration/test_savings.sh` | modify/create | wallet tests |
| `contrib/release/rupx-sign.c`, `contrib/release/CMakeLists.txt` (or root CMake), `attest.sh`, `verify-sigs.sh`, `allowed_signers`, `tests/integration/test_release_sigs.sh` | create/modify | hash-based release signing |
| `docs/shariah-rationale.md`, `docs/review-checklist.md`, `docs/spec-coverage.md`, `specs/001-rupx-protocol-v1/tasks.md`, `docs/superpowers/specs/2026-12-01-android-wallet-design.md` | modify | documents |

---

## Milestone 1: the SLH-DSA library

### Task 1: NIST vectors and the Python reference

**Files:**
- Create: `tests/vectors/gen/extract_acvp_slhdsa.py`, `tests/vectors/gen/test_ref_slhdsa.py`, `tests/vectors/slhdsa_nist.hex`
- Modify: `tests/vectors/gen/rupx_ref.py` (append an SLH-DSA section)

**Interfaces:**
- Produces (Python, `rupx_ref`): `slh_keygen(seed48: bytes) -> (pk32, sk64)`; `slh_sign(sk64, msg, ctx=b"", internal=False, addrnd=None) -> sig7856`; `slh_verify(pk32, msg, sig, ctx=b"", internal=False) -> bool`; constants `SLH_PK_LEN = 32`, `SLH_SK_LEN = 64`, `SLH_SIG_LEN = 7856`.
- Produces (file): `slhdsa_nist.hex` lines `name | input | expected`:
  - keygen: `acvp_kg_<tcId> | seed48 | pk32 sk64`
  - verify: `acvp_sv_<tcId> | pk32 varint(len) msg sig7856 | 01 or ERR:INVALID_SIG` (only external/pure/empty-context cases)

- [ ] **Step 1: Ask for the download.** Find the sizes first, then ask the user in chat, naming files, source and size, and wait for a yes:

```bash
D="$(mktemp -d "${TMPDIR:-/tmp}/acvp.XXXX")"; echo "$D"
for t in keyGen sigGen sigVer; do
  curl -sIL "https://raw.githubusercontent.com/usnistgov/ACVP-Server/master/gen-val/json-files/SLH-DSA-$t-FIPS205/internalProjection.json" | grep -i '^content-length' | tail -1
done
```

- [ ] **Step 2: After approval, download into that new empty directory** (untrusted data; read only with `python3 -I`):

```bash
for t in keyGen sigGen sigVer; do
  curl -sSfL -o "$D/$t.json" "https://raw.githubusercontent.com/usnistgov/ACVP-Server/master/gen-val/json-files/SLH-DSA-$t-FIPS205/internalProjection.json"
done
python3 -I -c "import json,sys; [print(f, len(json.load(open(f))['testGroups'])) for f in sys.argv[1:]]" "$D"/*.json
```

Expected: three files, each printing a group count. If the repository layout differs, look up the folder names on the ACVP-Server GitHub page before retrying; do not guess further URLs.

- [ ] **Step 3: Write the reference test (it fails: no `slh_*` yet).** `tests/vectors/gen/test_ref_slhdsa.py`:

```python
"""Check rupx_ref's SLH-DSA against every NIST ACVP SHA2-128s case.
Usage: python3 -I test_ref_slhdsa.py <dir with keyGen.json sigGen.json sigVer.json>"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rupx_ref as R

PS = "SLH-DSA-SHA2-128s"


def groups(path):
    for g in json.load(open(path))["testGroups"]:
        if g.get("parameterSet") == PS:
            yield g


def main(d):
    n = 0
    for g in groups(os.path.join(d, "keyGen.json")):
        for t in g["tests"]:
            seed = bytes.fromhex(t["skSeed"] + t["skPrf"] + t["pkSeed"])
            pk, sk = R.slh_keygen(seed)
            assert pk.hex().upper() == t["pk"].upper() and sk.hex().upper() == t["sk"].upper(), t["tcId"]
            n += 1
    for g in groups(os.path.join(d, "sigGen.json")):
        if g.get("preHash", "pure") != "pure" or not g.get("deterministic", False):
            continue
        internal = g.get("signatureInterface") == "internal"
        for t in g["tests"]:
            sig = R.slh_sign(bytes.fromhex(t["sk"]), bytes.fromhex(t["message"]),
                             bytes.fromhex(t.get("context", "")), internal=internal)
            assert sig.hex().upper() == t["signature"].upper(), t["tcId"]
            n += 1
    for g in groups(os.path.join(d, "sigVer.json")):
        if g.get("preHash", "pure") != "pure":
            continue
        internal = g.get("signatureInterface") == "internal"
        for t in g["tests"]:
            ok = R.slh_verify(bytes.fromhex(t["pk"]), bytes.fromhex(t["message"]), bytes.fromhex(t["signature"]),
                              bytes.fromhex(t.get("context", "")), internal=internal)
            assert ok == t["testPassed"], t["tcId"]
            n += 1
    print(f"ACVP {PS}: {n} cases pass")
    assert n > 0


if __name__ == "__main__":
    main(sys.argv[1])
```

ACVP field names can differ slightly between revisions. If a `KeyError` names a field, open the JSON (`python3 -I -c` with `json.load`, print one test's keys) and adjust the names. Never skip a case to make it pass.

Run: `python3 -I tests/vectors/gen/test_ref_slhdsa.py "$D"`
Expected: FAIL with `AttributeError: module 'rupx_ref' has no attribute 'slh_keygen'`.

- [ ] **Step 4: Append the reference to `rupx_ref.py`** (after the BIP340 section; `sha256` already exists there):

```python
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
    if len(pk) != SLH_PK_LEN or len(sig) != SLH_SIG_LEN:
        return False
    pk_seed, pk_root = pk[:16], pk[16:]
    m = _m_prime(msg, ctx, internal)
    R, sig_fors, sig_ht = sig[:SLH_N], sig[SLH_N:SLH_N + 2912], sig[SLH_N + 2912:]
    md, tree, leaf = _split(_h_msg(R, pk_seed, pk_root, m))
    adrs = _Adrs(); adrs.tree(tree); adrs.type(_FORS_TREE); adrs.keypair(leaf)
    pk_fors = _fors_pk_from_sig(sig_fors, md, pk_seed, adrs)
    return _ht_verify(pk_fors, sig_ht, pk_seed, tree, leaf, pk_root)
```

- [ ] **Step 5: Run the reference test.** Run: `python3 -I tests/vectors/gen/test_ref_slhdsa.py "$D"` (signing in Python takes several seconds per case). Expected: `ACVP SLH-DSA-SHA2-128s: <n> cases pass`. If a case fails, compare the failing step against FIPS 205 Algorithms 1–24; fix the reference, not the test.

- [ ] **Step 6: Write the extractor** `tests/vectors/gen/extract_acvp_slhdsa.py`. It keeps the cases the C API can run (keygen; external/pure/empty-context verify) and prints `slhdsa_nist.hex`:

```python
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
```

Run: `python3 -I tests/vectors/gen/extract_acvp_slhdsa.py "$D" > tests/vectors/slhdsa_nist.hex && grep -c '^acvp_' tests/vectors/slhdsa_nist.hex`
Expected: a count above 0 with at least one `acvp_kg_` and one `acvp_sv_` line. Record both counts; Task 2 pins them. If there are no empty-context verify cases, say so in the hex header and rely on keygen plus `slhdsa.hex` (the Python reference already passed every ACVP case).

- [ ] **Step 7: Commit is deferred** to the end of Task 3 (one commit per milestone). Leave `$D` in place until Task 3 is done.

### Task 2: SPEC §1.5, our vectors and the C library

**Files:**
- Modify: `SPEC.md` §1.5; `tests/vectors/gen/gen_vectors.py`; `lib/rupx-crypto/CMakeLists.txt`; `tests/CMakeLists.txt`
- Create: `tests/vectors/slhdsa.hex` (generated), `lib/rupx-crypto/include/rupx/slhdsa.h`, `lib/rupx-crypto/slhdsa.c`, `tests/unit/test_slhdsa.c`

**Interfaces:**
- Consumes: `R.slh_keygen`, `R.slh_sign`, `R.slh_verify` (Task 1).
- Produces (C):

```c
#define RUPX_SLHDSA_PK_LEN 32
#define RUPX_SLHDSA_SK_LEN 64
#define RUPX_SLHDSA_SIG_LEN 7856
void rupx_slhdsa_keygen(const uint8_t seed[48], uint8_t pk[32], uint8_t sk[64]);
void rupx_slhdsa_sign(const uint8_t sk[64], const uint8_t *msg, size_t len, uint8_t sig[RUPX_SLHDSA_SIG_LEN]);
int  rupx_slhdsa_verify(const uint8_t pk[32], const uint8_t *msg, size_t len, const uint8_t sig[RUPX_SLHDSA_SIG_LEN]);
     /* RUPX_OK or RUPX_ERR_INVALID_SIG */
```

- Produces (file): `slhdsa.hex`, the same two line formats as `slhdsa_nist.hex` plus `sign: name | sk[64] varint(len) msg | sig[7856]`.

- [ ] **Step 1: SPEC first.** Replace §1.5 with:

```markdown
### §1.5 Signatures

Two schemes, each signing 32-byte messages:

- **Schnorr.** BIP340 Schnorr signatures over secp256k1 with 32-byte x-only public keys and
  64-byte signatures. Verification is exactly BIP340 `Verify`.
- **SLH-DSA.** SLH-DSA-SHA2-128s as specified in FIPS 205 (n = 16, h = 63, d = 7, h′ = 9, a = 12,
  k = 14, lg w = 4, m = 30), used in **pure** mode with an **empty context**: the signed string is
  `M′ = 0x00 || 0x00 || M`. Public keys are 32 bytes (PK.seed ‖ PK.root) and signatures 7,856
  bytes. Verification is exactly FIPS 205 `slh_verify` with those parameters. It rests only on
  SHA-256, so it resists attacks on elliptic curves, including by quantum computers. Signers may
  sign deterministically or with fresh randomness; verifiers cannot tell and need not care.

Vectors: `tests/vectors/encoding.hex` (varint), `tests/vectors/hash.hex` (SHA-256, SHA-256d,
tagged), `tests/vectors/bip340.hex` (official BIP340 vectors), `tests/vectors/slhdsa_nist.hex`
(NIST ACVP SLH-DSA-SHA2-128s cases), `tests/vectors/slhdsa.hex` (keygen, deterministic signing,
and rejection of altered signatures, keys and messages)
```

- [ ] **Step 2: Generate `slhdsa.hex`.** In `gen_vectors.py` add, before `def write`:

```python
def slhdsa_vectors():
    lines = ["# slhdsa (SPEC.md §1.5): SLH-DSA-SHA2-128s, pure, empty context, deterministic signing",
             "# keygen: name | SK.seed SK.prf PK.seed | pk[32] sk[64]",
             "# sign:   name | sk[64] varint(len) msg | sig[7856]",
             "# verify: name | pk[32] varint(len) msg sig[7856] | 01 or ERR:INVALID_SIG"]
    pk, sk = R.slh_keygen(bytes(range(48)))
    lines.append(f"slh_keygen_0 | {bytes(range(48)).hex()} | {(pk + sk).hex()}")
    pk2, sk2 = R.slh_keygen(R.sha256(b"rupx slh 2") + R.sha256(b"rupx slh 3")[:16])
    lines.append(f"slh_keygen_1 | {(R.sha256(b'rupx slh 2') + R.sha256(b'rupx slh 3')[:16]).hex()} | {(pk2 + sk2).hex()}")
    msg = R.sha256(b"rupx sighash")          # consensus signs 32-byte sighashes
    sig = R.slh_sign(sk, msg)
    lines.append(f"slh_sign_32 | {sk.hex()}{R.varint_encode(32).hex()}{msg.hex()} | {sig.hex()}")
    sig_empty = R.slh_sign(sk2, b"")
    lines.append(f"slh_sign_empty | {sk2.hex()}{R.varint_encode(0).hex()} | {sig_empty.hex()}")

    def ver(name, pk_, m, s, ok):
        assert R.slh_verify(pk_, m, s) == ok, name
        lines.append(f"{name} | {pk_.hex()}{R.varint_encode(len(m)).hex()}{m.hex()}{s.hex()} | {'01' if ok else 'ERR:INVALID_SIG'}")

    def flip(b, i):
        b = bytearray(b); b[i] ^= 1; return bytes(b)

    ver("slh_verify_ok", pk, msg, sig, True)
    ver("slh_verify_empty_ok", pk2, b"", sig_empty, True)
    ver("slh_verify_wrong_key", pk2, msg, sig, False)
    ver("slh_verify_wrong_msg", pk, flip(msg, 0), sig, False)
    for name, i in (("R", 0), ("fors", 16 + 100), ("ht_first", 16 + 2912), ("ht_last", 7855)):
        ver(f"slh_verify_flip_{name}", pk, msg, flip(sig, i), False)
    ver("slh_verify_flip_pk_seed", flip(pk, 0), msg, sig, False)
    ver("slh_verify_flip_pk_root", flip(pk, 31), msg, sig, False)
    return lines
```

and in `main`: `write(directory, "slhdsa.hex", slhdsa_vectors())`.

Run: `python3 -I tests/vectors/gen/gen_vectors.py tests/vectors && git status --short tests/vectors`
Expected: only `slhdsa.hex` is new; no other vector file changes (if one does, stop and find out why).

- [ ] **Step 3: Write the failing C test** `tests/unit/test_slhdsa.c`:

```c
/* SPEC.md §1.5 SLH-DSA-SHA2-128s against tests/vectors/slhdsa_nist.hex and slhdsa.hex. */
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/slhdsa.h"
#include "rupx_test.h"
#include "vectors.h"

typedef struct { int kg, sign, ok, bad; } counts;

static int msg_at(const uint8_t *p, size_t len, size_t *off, const uint8_t **msg, size_t *mlen) {
    rupx_reader r;
    uint64_t n;
    rupx_reader_init(&r, p, len);
    if (rupx_read_varint(&r, &n) || rupx_reader_remaining(&r) < n) return 0;
    *msg = p + r.pos; *mlen = (size_t)n; *off = r.pos + (size_t)n;
    return 1;
}

static int check(const rupx_vector *v, void *p) {
    counts *c = p;
    if (strstr(v->name, "_kg_") || strstr(v->name, "_keygen_")) {
        uint8_t pk[32], sk[64];
        RUPX_CHECK_EQ_INT(v->input_len, 48);
        rupx_slhdsa_keygen(v->input, pk, sk);
        RUPX_CHECK(memcmp(pk, v->expected, 32) == 0 && memcmp(sk, v->expected + 32, 64) == 0);
        c->kg++;
    } else if (strstr(v->name, "_sign_")) {
        static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
        const uint8_t *m; size_t ml, off;
        RUPX_CHECK(msg_at(v->input + 64, v->input_len - 64, &off, &m, &ml));
        rupx_slhdsa_sign(v->input, m, ml, sig);
        RUPX_CHECK(memcmp(sig, v->expected, RUPX_SLHDSA_SIG_LEN) == 0);
        RUPX_CHECK_EQ_INT(rupx_slhdsa_verify(v->input + 32 /* sk holds PK.seed||PK.root at 32 */, m, ml, sig), RUPX_OK);
        c->sign++;
    } else {
        const uint8_t *m; size_t ml, off;
        RUPX_CHECK(msg_at(v->input + 32, v->input_len - 32, &off, &m, &ml));
        RUPX_CHECK_EQ_INT(v->input_len, 32 + off + RUPX_SLHDSA_SIG_LEN);
        RUPX_CHECK_EQ_INT(rupx_slhdsa_verify(v->input, m, ml, v->input + 32 + off),
                          v->error ? RUPX_ERR_INVALID_SIG : RUPX_OK);
        if (v->error) c->bad++; else c->ok++;
    }
    return 0;
}

RUPX_TEST(test_slhdsa_ours) {
    counts c = {0, 0, 0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/slhdsa.hex", check, &c), 14);
    RUPX_CHECK_EQ_INT(c.kg, 2);
    RUPX_CHECK_EQ_INT(c.sign, 2);
    RUPX_CHECK_EQ_INT(c.ok, 2);
    RUPX_CHECK_EQ_INT(c.bad, 8);
}

RUPX_TEST(test_slhdsa_nist) {
    counts c = {0, 0, 0, 0};
    /* Replace NIST_TOTAL / NIST_KG with the counts printed by Task 1 Step 6. */
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/slhdsa_nist.hex", check, &c), NIST_TOTAL);
    RUPX_CHECK_EQ_INT(c.kg, NIST_KG);
}
```

Before running, replace `NIST_TOTAL` and `NIST_KG` with the literal numbers from Task 1 Step 6 (the plan cannot know them in advance; they are counts, not behaviour). In the sign branch, the public key passed to verify is `sk + 32`: SK layout is SK.seed ‖ SK.prf ‖ PK.seed ‖ PK.root, so bytes 32..63 are exactly the public key.

Register in `tests/CMakeLists.txt` next to `test_schnorr`:

```cmake
rupx_add_test(test_slhdsa unit/test_slhdsa.c LIBS rupx-crypto)
```

Run: `cmake --build build 2>&1 | tail -3`
Expected: FAIL, `rupx/slhdsa.h: No such file or directory`.

- [ ] **Step 4: Header** `lib/rupx-crypto/include/rupx/slhdsa.h`:

```c
/* SPEC.md §1.5: SLH-DSA-SHA2-128s (FIPS 205), pure mode, empty context. Clean-room; no heap, no I/O. */
#ifndef RUPX_SLHDSA_H
#define RUPX_SLHDSA_H

#include <stddef.h>
#include <stdint.h>

#define RUPX_SLHDSA_PK_LEN 32
#define RUPX_SLHDSA_SK_LEN 64
#define RUPX_SLHDSA_SIG_LEN 7856

/* seed = SK.seed || SK.prf || PK.seed (16 bytes each); sk = SK.seed || SK.prf || PK.seed || PK.root. */
void rupx_slhdsa_keygen(const uint8_t seed[48], uint8_t pk[RUPX_SLHDSA_PK_LEN], uint8_t sk[RUPX_SLHDSA_SK_LEN]);
/* Deterministic (opt_rand = PK.seed). Slow: ~2 million SHA-256 compressions. */
void rupx_slhdsa_sign(const uint8_t sk[RUPX_SLHDSA_SK_LEN], const uint8_t *msg, size_t len,
                      uint8_t sig[RUPX_SLHDSA_SIG_LEN]);
/* RUPX_OK or RUPX_ERR_INVALID_SIG. Under 2 KB of stack. */
int rupx_slhdsa_verify(const uint8_t pk[RUPX_SLHDSA_PK_LEN], const uint8_t *msg, size_t len,
                       const uint8_t sig[RUPX_SLHDSA_SIG_LEN]);

#endif
```

- [ ] **Step 5: Implementation** `lib/rupx-crypto/slhdsa.c` (mirrors the Python reference step for step):

```c
/* SPEC.md §1.5: SLH-DSA-SHA2-128s, clean-room from FIPS 205 (Algorithms 1-24 and §11.2.1).
 * No heap, no I/O. Hash calls share one precomputed SHA-256 state of PK.seed || 0^48. */
#include "rupx/slhdsa.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"

#define N 16
#define HP 9
#define D 7
#define A 12
#define K 14
#define W 16
#define LEN1 32
#define LEN 35
#define FORS_SIG (K * (A + 1) * N) /* 2912 */
#define XMSS_SIG ((LEN + HP) * N)  /* 704 */

enum { WOTS_HASH, WOTS_PK, TREE, FORS_TREE, FORS_ROOTS, WOTS_PRF, FORS_PRF };

typedef uint8_t adrs[32];
typedef struct {
    rupx_sha256_ctx seeded; /* after PK.seed || 0^(64-n): exactly one block */
    const uint8_t *sk_seed; /* NULL when only verifying */
} slh_ctx;

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void set_layer(adrs a, uint32_t v) { put32(a, v); }
static void set_tree(adrs a, uint64_t t) { memset(a + 4, 0, 4); put32(a + 8, (uint32_t)(t >> 32)); put32(a + 12, (uint32_t)t); }
static void set_type(adrs a, uint32_t t) { put32(a + 16, t); memset(a + 20, 0, 12); }
static void set_keypair(adrs a, uint32_t v) { put32(a + 20, v); }
static uint32_t get_keypair(const adrs a) { return get32(a + 20); }
static void set_chain(adrs a, uint32_t v) { put32(a + 24, v); } /* also tree height */
static void set_hash(adrs a, uint32_t v) { put32(a + 28, v); }  /* also tree index */
static uint32_t get_index(const adrs a) { return get32(a + 28); }

static void ctx_init(slh_ctx *c, const uint8_t pk_seed[N], const uint8_t *sk_seed) {
    static const uint8_t zeros[64 - N] = {0};
    rupx_sha256_init(&c->seeded);
    rupx_sha256_write(&c->seeded, pk_seed, N);
    rupx_sha256_write(&c->seeded, zeros, sizeof zeros);
    c->sk_seed = sk_seed;
}

/* F, H, T_l and PRF (category 1): Trunc_n(SHA-256(PK.seed || 0^48 || ADRSc || in)). in may alias out. */
static void th(const slh_ctx *c, const adrs a, const uint8_t *in, size_t len, uint8_t out[N]) {
    rupx_sha256_ctx h = c->seeded;
    uint8_t ac[22], d[32];
    ac[0] = a[3];
    memcpy(ac + 1, a + 8, 8);
    ac[9] = a[19];
    memcpy(ac + 10, a + 20, 12);
    rupx_sha256_write(&h, ac, sizeof ac);
    rupx_sha256_write(&h, in, len);
    rupx_sha256_final(&h, d);
    memcpy(out, d, N);
}

static void base_2b(const uint8_t *x, unsigned b, unsigned out_len, uint32_t *out) {
    unsigned in = 0, bits = 0, i;
    uint32_t total = 0;
    for (i = 0; i < out_len; i++) {
        while (bits < b) { total = (total << 8) | x[in++]; bits += 8; }
        bits -= b;
        out[i] = (total >> bits) & ((1u << b) - 1);
    }
}

static void chain(const slh_ctx *c, uint8_t x[N], uint32_t i, uint32_t s, adrs a) {
    uint32_t j;
    for (j = i; j < i + s; j++) { set_hash(a, j); th(c, a, x, N, x); }
}

static void wots_digits(const uint8_t m[N], uint32_t msg[LEN]) {
    uint32_t csum = 0;
    uint8_t cb[2];
    unsigned i;
    base_2b(m, 4, LEN1, msg);
    for (i = 0; i < LEN1; i++) csum += W - 1 - msg[i];
    csum <<= 4; /* (8 - (len2 * lg_w mod 8)) mod 8 */
    cb[0] = (uint8_t)(csum >> 8);
    cb[1] = (uint8_t)csum;
    base_2b(cb, 4, LEN - LEN1, msg + LEN1);
}

static void wots_sk(const slh_ctx *c, const adrs a, uint32_t i, uint8_t out[N]) {
    adrs s;
    memcpy(s, a, 32);
    set_type(s, WOTS_PRF);
    set_keypair(s, get_keypair(a));
    set_chain(s, i);
    th(c, s, c->sk_seed, N, out);
}

static void wots_pk(const slh_ctx *c, const adrs a, const uint8_t tmp[LEN * N], uint8_t pk[N]) {
    adrs p;
    memcpy(p, a, 32);
    set_type(p, WOTS_PK);
    set_keypair(p, get_keypair(a));
    th(c, p, tmp, LEN * N, pk);
}

static void wots_pkgen(const slh_ctx *c, adrs a, uint8_t pk[N]) {
    uint8_t tmp[LEN * N];
    unsigned i;
    for (i = 0; i < LEN; i++) {
        wots_sk(c, a, i, tmp + i * N);
        set_chain(a, i);
        chain(c, tmp + i * N, 0, W - 1, a);
    }
    wots_pk(c, a, tmp, pk);
}

static void wots_sign(const slh_ctx *c, const uint8_t m[N], adrs a, uint8_t *sig) {
    uint32_t msg[LEN];
    unsigned i;
    wots_digits(m, msg);
    for (i = 0; i < LEN; i++) {
        wots_sk(c, a, i, sig + i * N);
        set_chain(a, i);
        chain(c, sig + i * N, 0, msg[i], a);
    }
}

/* m may alias pk: the digits are taken before pk is written. */
static void wots_pk_from_sig(const slh_ctx *c, const uint8_t *sig, const uint8_t m[N], adrs a, uint8_t pk[N]) {
    uint32_t msg[LEN];
    uint8_t tmp[LEN * N];
    unsigned i;
    wots_digits(m, msg);
    memcpy(tmp, sig, sizeof tmp);
    for (i = 0; i < LEN; i++) {
        set_chain(a, i);
        chain(c, tmp + i * N, msg[i], W - 1 - msg[i], a);
    }
    wots_pk(c, a, tmp, pk);
}

static void xmss_node(const slh_ctx *c, uint32_t i, uint32_t z, adrs a, uint8_t out[N]) {
    uint8_t lr[2 * N];
    if (z == 0) {
        set_type(a, WOTS_HASH);
        set_keypair(a, i);
        wots_pkgen(c, a, out);
        return;
    }
    xmss_node(c, 2 * i, z - 1, a, lr);
    xmss_node(c, 2 * i + 1, z - 1, a, lr + N);
    set_type(a, TREE);
    set_chain(a, z);
    set_hash(a, i);
    th(c, a, lr, 2 * N, out);
}

static void xmss_sign(const slh_ctx *c, const uint8_t m[N], uint32_t idx, adrs a, uint8_t *sig) {
    unsigned j;
    for (j = 0; j < HP; j++) xmss_node(c, (idx >> j) ^ 1u, j, a, sig + LEN * N + j * N);
    set_type(a, WOTS_HASH);
    set_keypair(a, idx);
    wots_sign(c, m, a, sig);
}

/* Climb from a leaf to the root; used by XMSS (h' levels) and FORS (a levels). */
static void climb(const slh_ctx *c, uint8_t node[N], uint32_t leaf_bits, const uint8_t *auth, unsigned levels, adrs a) {
    uint8_t buf[2 * N];
    unsigned k;
    for (k = 0; k < levels; k++) {
        set_chain(a, k + 1);
        if (((leaf_bits >> k) & 1) == 0) {
            set_hash(a, get_index(a) / 2);
            memcpy(buf, node, N);
            memcpy(buf + N, auth + k * N, N);
        } else {
            set_hash(a, (get_index(a) - 1) / 2);
            memcpy(buf, auth + k * N, N);
            memcpy(buf + N, node, N);
        }
        th(c, a, buf, 2 * N, node);
    }
}

static void xmss_pk_from_sig(const slh_ctx *c, uint32_t idx, const uint8_t *sig, const uint8_t m[N], adrs a,
                             uint8_t root[N]) {
    set_type(a, WOTS_HASH);
    set_keypair(a, idx);
    wots_pk_from_sig(c, sig, m, a, root);
    set_type(a, TREE);
    set_hash(a, idx);
    climb(c, root, idx, sig + LEN * N, HP, a);
}

static void ht_sign(const slh_ctx *c, const uint8_t m[N], uint64_t tree, uint32_t leaf, uint8_t *sig) {
    adrs a;
    uint8_t root[N];
    unsigned j;
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    xmss_sign(c, m, leaf, a, sig);
    xmss_pk_from_sig(c, leaf, sig, m, a, root);
    for (j = 1; j < D; j++) {
        leaf = (uint32_t)(tree & ((1u << HP) - 1));
        tree >>= HP;
        set_layer(a, j);
        set_tree(a, tree);
        xmss_sign(c, root, leaf, a, sig + j * XMSS_SIG);
        if (j < D - 1) xmss_pk_from_sig(c, leaf, sig + j * XMSS_SIG, root, a, root);
    }
}

static int ht_verify(const slh_ctx *c, const uint8_t m[N], const uint8_t *sig, uint64_t tree, uint32_t leaf,
                     const uint8_t pk_root[N]) {
    adrs a;
    uint8_t node[N];
    unsigned j;
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    xmss_pk_from_sig(c, leaf, sig, m, a, node);
    for (j = 1; j < D; j++) {
        leaf = (uint32_t)(tree & ((1u << HP) - 1));
        tree >>= HP;
        set_layer(a, j);
        set_tree(a, tree);
        xmss_pk_from_sig(c, leaf, sig + j * XMSS_SIG, node, a, node);
    }
    return memcmp(node, pk_root, N) == 0;
}

static void fors_sk(const slh_ctx *c, const adrs a, uint32_t idx, uint8_t out[N]) {
    adrs s;
    memcpy(s, a, 32);
    set_type(s, FORS_PRF);
    set_keypair(s, get_keypair(a));
    set_hash(s, idx);
    th(c, s, c->sk_seed, N, out);
}

static void fors_node(const slh_ctx *c, uint32_t i, uint32_t z, adrs a, uint8_t out[N]) {
    uint8_t lr[2 * N];
    if (z == 0) {
        fors_sk(c, a, i, lr);
        set_chain(a, 0);
        set_hash(a, i);
        th(c, a, lr, N, out);
        return;
    }
    fors_node(c, 2 * i, z - 1, a, lr);
    fors_node(c, 2 * i + 1, z - 1, a, lr + N);
    set_chain(a, z);
    set_hash(a, i);
    th(c, a, lr, 2 * N, out);
}

static void fors_sign(const slh_ctx *c, const uint8_t md[21], adrs a, uint8_t *sig) {
    uint32_t idx[K];
    unsigned i, j;
    base_2b(md, A, K, idx);
    for (i = 0; i < K; i++) {
        uint8_t *s = sig + i * (A + 1) * N;
        fors_sk(c, a, (i << A) + idx[i], s);
        for (j = 0; j < A; j++) fors_node(c, (i << (A - j)) + ((idx[i] >> j) ^ 1u), j, a, s + N + j * N);
    }
}

static void fors_pk_from_sig(const slh_ctx *c, const uint8_t *sig, const uint8_t md[21], adrs a, uint8_t pk[N]) {
    uint32_t idx[K];
    uint8_t roots[K * N];
    adrs p;
    unsigned i;
    base_2b(md, A, K, idx);
    for (i = 0; i < K; i++) {
        const uint8_t *s = sig + i * (A + 1) * N;
        set_chain(a, 0);
        set_hash(a, (i << A) + idx[i]);
        th(c, a, s, N, roots + i * N);
        climb(c, roots + i * N, idx[i], s + N, A, a);
    }
    memcpy(p, a, 32);
    set_type(p, FORS_ROOTS);
    set_keypair(p, get_keypair(a));
    th(c, p, roots, sizeof roots, pk);
}

static const uint8_t PREFIX[2] = {0, 0}; /* pure mode, empty context: M' = 0x00 || 0x00 || M */

/* H_msg = MGF1-SHA-256(R || PK.seed || SHA-256(R || PK.seed || PK.root || M'), 30): one block. */
static void h_msg(const uint8_t R[N], const uint8_t pk[32], const uint8_t *m, size_t len, uint8_t dg[30]) {
    static const uint8_t ctr[4] = {0, 0, 0, 0};
    rupx_sha256_ctx h;
    uint8_t inner[32], out[32];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, R, N);
    rupx_sha256_write(&h, pk, 32);
    rupx_sha256_write(&h, PREFIX, 2);
    rupx_sha256_write(&h, m, len);
    rupx_sha256_final(&h, inner);
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, R, N);
    rupx_sha256_write(&h, pk, N);
    rupx_sha256_write(&h, inner, 32);
    rupx_sha256_write(&h, ctr, 4);
    rupx_sha256_final(&h, out);
    memcpy(dg, out, 30);
}

/* PRF_msg = Trunc_n(HMAC-SHA-256(SK.prf, opt_rand || M')). */
static void prf_msg(const uint8_t sk_prf[N], const uint8_t opt[N], const uint8_t *m, size_t len, uint8_t R[N]) {
    rupx_sha256_ctx h;
    uint8_t k[64], d[32];
    unsigned i;
    memset(k, 0x36, sizeof k);
    for (i = 0; i < N; i++) k[i] ^= sk_prf[i];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, k, sizeof k);
    rupx_sha256_write(&h, opt, N);
    rupx_sha256_write(&h, PREFIX, 2);
    rupx_sha256_write(&h, m, len);
    rupx_sha256_final(&h, d);
    memset(k, 0x5c, sizeof k);
    for (i = 0; i < N; i++) k[i] ^= sk_prf[i];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, k, sizeof k);
    rupx_sha256_write(&h, d, 32);
    rupx_sha256_final(&h, d);
    memcpy(R, d, N);
}

static void split(const uint8_t dg[30], uint64_t *tree, uint32_t *leaf) {
    uint64_t t = 0;
    unsigned i;
    for (i = 21; i < 28; i++) t = (t << 8) | dg[i];
    *tree = t & ((1ull << 54) - 1);
    *leaf = (((uint32_t)dg[28] << 8) | dg[29]) & ((1u << HP) - 1);
}

void rupx_slhdsa_keygen(const uint8_t seed[48], uint8_t pk[32], uint8_t sk[64]) {
    slh_ctx c;
    adrs a;
    memcpy(sk, seed, 48);
    memcpy(pk, seed + 32, N);
    ctx_init(&c, pk, sk);
    memset(a, 0, sizeof a);
    set_layer(a, D - 1);
    xmss_node(&c, 0, HP, a, pk + N);
    memcpy(sk + 48, pk + N, N);
}

void rupx_slhdsa_sign(const uint8_t sk[64], const uint8_t *msg, size_t len, uint8_t sig[RUPX_SLHDSA_SIG_LEN]) {
    slh_ctx c;
    adrs a;
    uint8_t dg[30], pk_fors[N];
    uint64_t tree;
    uint32_t leaf;
    ctx_init(&c, sk + 32, sk);
    prf_msg(sk + N, sk + 32, msg, len, sig); /* deterministic: opt_rand = PK.seed */
    h_msg(sig, sk + 32, msg, len, dg);
    split(dg, &tree, &leaf);
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    set_type(a, FORS_TREE);
    set_keypair(a, leaf);
    fors_sign(&c, dg, a, sig + N);
    fors_pk_from_sig(&c, sig + N, dg, a, pk_fors);
    ht_sign(&c, pk_fors, tree, leaf, sig + N + FORS_SIG);
}

int rupx_slhdsa_verify(const uint8_t pk[32], const uint8_t *msg, size_t len, const uint8_t sig[RUPX_SLHDSA_SIG_LEN]) {
    slh_ctx c;
    adrs a;
    uint8_t dg[30], pk_fors[N];
    uint64_t tree;
    uint32_t leaf;
    ctx_init(&c, pk, NULL);
    h_msg(sig, pk, msg, len, dg);
    split(dg, &tree, &leaf);
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    set_type(a, FORS_TREE);
    set_keypair(a, leaf);
    fors_pk_from_sig(&c, sig + N, dg, a, pk_fors);
    return ht_verify(&c, pk_fors, sig + N + FORS_SIG, tree, leaf, pk + N) ? RUPX_OK : RUPX_ERR_INVALID_SIG;
}
```

Copying `rupx_sha256_ctx` by value (`rupx_sha256_ctx h = c->seeded;`) is safe because the opaque state holds only words and bytes (no pointers); confirm by reading `lib/rupx-crypto/hash.c` and the vendored `secp256k1_sha256` struct before relying on it.

Add `slhdsa.c` to the `rupx-crypto` source list in `lib/rupx-crypto/CMakeLists.txt` next to `schnorr.c`, and to the MCU core source list if that list is separate (grep for `schnorr.c` in all `CMakeLists.txt` and mirror every occurrence).

- [ ] **Step 6: Run.** `cmake --build build && ctest --test-dir build -R test_slhdsa --output-on-failure`
Expected: PASS for `test_slhdsa`. If `slhdsa.hex` passes but a NIST keygen fails, the bug is in the shared code path both use; diff intermediate values against the Python reference.

- [ ] **Step 7: Mutation check.** Change `csum <<= 4;` to `csum <<= 3;`, `touch lib/rupx-crypto/slhdsa.c`, rebuild, and confirm `test_slhdsa` FAILS; revert and `touch` again.

### Task 3: fuzz harness, devices, benchmark; commit milestone 1

**Files:**
- Create: `tests/fuzz/fuzz_slhdsa.c`
- Modify: `tests/fuzz/CMakeLists.txt`, `tests/docs/check_constitution.py` (E1 list), `tests/mcu/vectors.cmake`, `tests/mcu/checks.c`, `tests/bench/bench_device.c`, `docs/spec-coverage.md` (regenerated), `specs/001-rupx-protocol-v1/tasks.md`

**Interfaces:** Consumes `rupx_slhdsa_verify`, `rupx_slhdsa_sign`, `rupx_slhdsa_keygen`.

- [ ] **Step 1: Fuzz harness** `tests/fuzz/fuzz_slhdsa.c`:

```c
/* Fuzz SLH-DSA verification (§1.5): any pk, message and signature bytes must give OK or
 * INVALID_SIG, never a crash or out-of-bounds read. Input: pk[32] || sig[7856] || message. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rupx/error.h"
#include "rupx/slhdsa.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
    uint8_t pk[RUPX_SLHDSA_PK_LEN] = {0};
    int r;
    size_t take = size < sizeof pk ? size : sizeof pk;
    memcpy(pk, data, take);
    data += take, size -= take;
    memset(sig, 0, sizeof sig);
    take = size < sizeof sig ? size : sizeof sig;
    memcpy(sig, data, take);
    data += take, size -= take;
    r = rupx_slhdsa_verify(pk, data, size, sig);
    if (r != RUPX_OK && r != RUPX_ERR_INVALID_SIG) __builtin_trap();
    return 0;
}
```

In `tests/fuzz/CMakeLists.txt`: add `set(SEEDS_fuzz_slhdsa ${VDIR}/slhdsa.hex)` and append `fuzz_slhdsa` to the `foreach` list. In `check_constitution.py` line ~123, append `"fuzz_slhdsa"` to the E1 harness list, and add `fuzz_slhdsa` to the harness list in the module docstring or any README that lists harnesses (grep `fuzz_address` to find them all).

Run: `cmake --build build && ctest --test-dir build -R 'fuzz_slhdsa_smoke|constitution' --output-on-failure`
Expected: PASS.

- [ ] **Step 2: Devices.** In `tests/mcu/vectors.cmake`, add `${_vdir}/slhdsa.hex` to `RUPX_MCU_VECTOR_FILES`. In `tests/mcu/checks.c`, add a checker beside `check_bip340` that runs only `slh_verify_*` lines (signing on devices is too slow for CI; `slh_keygen_*`/`slh_sign_*` are skipped and not counted, the same way `check_bip340` skips signing) and register it in the suite table with name `"slhdsa"`. Follow the exact shape of `check_bip340` (read lines 80–110 and 235–255 first). The verify input layout is `pk[32] varint(len) msg sig[7856]`.

Run (host build of the harness): `cmake --build build && ctest --test-dir build -R mcu --output-on-failure`
Then the devices: `cmake --preset mcu && cmake --build --preset mcu && tests/mcu/run_qemu.sh build-mcu/tests/mcu/rupx-mcu-stm32f405.elf 600`, and the same for `mcu-m0`, `mcu-rv32`, `mcu-esp32`, `mcu-esp32s3` (image names as in `tests/integration/run_quickstart.sh`; toolchains under `~/.local/rupx-toolchains`, see that script for `PATH`/`QEMU_DIR`/`ESP_QEMU_DIR`).
Expected: every device reports all vectors passed. If the M0 build runs out of stack, report the measured need instead of raising limits silently.

- [ ] **Step 3: Benchmark.** In `tests/bench/bench_device.c`, add a section following the existing ones that times `rupx_slhdsa_keygen` once, `rupx_slhdsa_sign` once, and `rupx_slhdsa_verify` 20 times on a fixed seed and 32-byte message, printing `slhdsa_keygen_ms`, `slhdsa_sign_ms`, `slhdsa_verify_ms` in the file's existing output style. Run `build/tests/bench_device` and note the numbers for the commit message.

- [ ] **Step 4: Coverage and tasks.** Run `python3 -I tests/docs/check_spec_coverage.py . --write` and confirm `docs/spec-coverage.md` lists `slhdsa.hex` and `slhdsa_nist.hex` as named and pinned. In `specs/001-rupx-protocol-v1/tasks.md`, add a new phase before the testnet tasks:

```markdown
## Phase 11: Post-quantum savings (before T132)

Design: docs/superpowers/specs/2026-12-05-post-quantum-savings-design.md

- [X] T135 SLH-DSA-SHA2-128s library (SPEC §1.5): Python reference checked against NIST ACVP, `slhdsa.c`, vectors, fuzz harness, MCU runs, benchmark
- [ ] T136 `PAY_PQ` output type and version 3 addresses (SPEC §2, §7.4)
- [ ] T137 Wallet savings pocket and post-quantum keys from the 24 words (SPEC §9.5)
- [ ] T138 Hash-based release signing; Shariah rationale; review checklist
```

Also add to T132's "Waiting on" note: "Phase 11 complete", and to T133's scope: "`lib/rupx-crypto/slhdsa.c`".

- [ ] **Step 5: Full suites.** Run normal, ASan and UBSan:

```bash
cmake --build build && ctest --test-dir build -j6
cmake --build build-asan && ctest --test-dir build-asan -j6
cmake --build build-ubsan && ctest --test-dir build-ubsan -j6
```

Expected: 0 failures in all three. Run them one at a time on a quiet machine if integration tests time out (known flake under CPU load); never commit on a red run.

- [ ] **Step 6: Commit milestone 1.**

```bash
git add SPEC.md lib/rupx-crypto tests/unit/test_slhdsa.c tests/CMakeLists.txt tests/vectors tests/fuzz/fuzz_slhdsa.c \
  tests/fuzz/CMakeLists.txt tests/docs/check_constitution.py tests/mcu tests/bench/bench_device.c docs/spec-coverage.md \
  specs/001-rupx-protocol-v1/tasks.md
git status --short   # nothing unexpected staged; tests/fuzz/corpus untouched
git commit -m "feat(crypto): SLH-DSA-SHA2-128s, clean-room from FIPS 205 (T135)

Checked against NIST ACVP; runs on all MCU targets. Bench: <paste numbers>.

rm -rf "$D"
```

---

## Milestone 2: `PAY_PQ` in consensus

### Task 4: SPEC, reference and vectors for `PAY_PQ`

**Files:**
- Modify: `SPEC.md` §2.1, §2.6, §2.7, §7.4; `tests/vectors/gen/rupx_ref.py`; `tests/vectors/gen/gen_vectors.py`
- Regenerated: `tests/vectors/tx.hex`, `tests/vectors/tx_validate.hex`, `tests/vectors/wallet_addrs.hex`, `tests/vectors/block.hex` (only if a coinbase case is added)

**Interfaces:**
- Produces (Python): `R.PAY_PQ = 3`; `R.pq_address(net, pk32)` (bech32m v3).

- [ ] **Step 1: SPEC edits.**
  - §2.1, after the `NULL_DATA` bullet:
    `  - \`0x03\` \`PAY_PQ\`: payload = 32 raw bytes, an SLH-DSA-SHA2-128s public key (§1.5).`
  - §2.6, replace "Only `SIGHASH_ALL` exists in v1: a signature is exactly 64 bytes; any other length is `INVALID_SIG`." with:
    "Only `SIGHASH_ALL` exists in v1: a Schnorr signature is exactly 64 bytes and an SLH-DSA signature exactly 7,856 bytes; any other length is `INVALID_SIG`."
  - §2.7, after the `PAY_KEY` bullet:
    ```markdown
    - `PAY_PQ`: the witness MUST be exactly one item, a 7,856-byte SLH-DSA signature (§1.5) valid
      for the output's key over the 32-byte `sighash_i`.
    ```
  - §7.4, extend the first paragraph: "Version 3 pays a post-quantum key: bech32m(hrp, `0x03 || SLH-DSA key[32]`) → `PAY_PQ`." Extend the second paragraph: "The same holds for a transaction that spends only `PAY_SCRIPT` and `PAY_PQ` outputs." Add `version 3` to the `wallet_addrs.hex` description.
  - Read §2.2 and §4 for any list of allowed coinbase output types; if one exists, add `PAY_PQ`. (§2.1's parse rule already governs coinbase outputs; `block.c:141` mirrors it.)

- [ ] **Step 2: Reference.** In `rupx_ref.py`:
  - `PAY_KEY, PAY_SCRIPT, NULL_DATA, PAY_PQ = 0, 1, 2, 3`
  - In `parse_tx` and `_tx_end`, change `if typ in (PAY_KEY, PAY_SCRIPT):` to `if typ in (PAY_KEY, PAY_SCRIPT, PAY_PQ):`.
  - In `validate_tx`, before `else:` (the script branch):

```python
        elif c[1] == PAY_PQ:
            if len(items) != 1 or len(items[0]) != SLH_SIG_LEN or not slh_verify(c[2], sh, items[0]):
                raise Invalid("INVALID_SIG")
```

  - Beside `key_address`:

```python
def pq_address(net, pk):
    return bech32m_encode(HRPS[net], convertbits(bytes([3]) + pk, 8, 5))
```

(match `key_address`'s exact body and hrp lookup; read it first.)

- [ ] **Step 3: Vectors.** In `gen_vectors.py`:
  - `tx_vectors()`: add one parse case with a `PAY_PQ` output (valid) and keep the existing unknown-type case, changing its type byte from `0x03` to `0x04` if it currently uses `0x03` (grep `OUTPUT_TYPE` in that function first).
  - `tx_validate_vectors()`: extend `build` so a signer may be an SLH-DSA secret key (a `bytes` of length 64) and add cases. Insert before `return lines`:

```python
    pq_pk, pq_sk = R.slh_keygen(R.sha256(b"rupx pq coin")[:32] + R.sha256(b"rupx pq seed")[:16])
    pq_pk2, _ = R.slh_keygen(R.sha256(b"rupx pq other")[:32] + R.sha256(b"rupx pq seed2")[:16])
    coin_q = (2_000_000, R.PAY_PQ, pq_pk, 100, 0)

    def pq_tx(coin, outs, sig_mut=None, items=None):
        tx = build(inp1, [coin], outs)
        if items is not None:
            tx["witnesses"] = [items]
            return tx
        spent = [(coin[0], coin[1], coin[2])]
        sig = R.slh_sign(pq_sk, R.sighash(tx, spent, 0))
        tx["witnesses"] = [[sig_mut(sig) if sig_mut else sig]]
        return tx

    flip = lambda s, i: s[:i] + bytes([s[i] ^ 1]) + s[i + 1:]
    out_q = [(1_990_000, R.PAY_PQ, pq_pk2)]
    vec("pay_pq_ok", pq_tx(coin_q, out_q), [coin_q], 200, "OK")
    vec("pay_pq_to_key_ok", pq_tx(coin_q, [(1_990_000, R.PAY_KEY, h(41))]), [coin_q], 200, "OK")
    vec("pay_pq_wrong_key", pq_tx((2_000_000, R.PAY_PQ, pq_pk2, 100, 0), out_q), [(2_000_000, R.PAY_PQ, pq_pk2, 100, 0)], 200, "ERR:INVALID_SIG")
    vec("pay_pq_bit_flip", pq_tx(coin_q, out_q, lambda s: flip(s, 4000)), [coin_q], 200, "ERR:INVALID_SIG")
    vec("pay_pq_short_sig", pq_tx(coin_q, out_q, lambda s: s[:-1]), [coin_q], 200, "ERR:INVALID_SIG")
    vec("pay_pq_long_sig", pq_tx(coin_q, out_q, lambda s: s + b"\x00"), [coin_q], 200, "ERR:INVALID_SIG")
    vec("pay_pq_schnorr_sig", pq_tx(coin_q, out_q, items=[bytes(64)]), [coin_q], 200, "ERR:INVALID_SIG")
    vec("pay_pq_two_items", pq_tx(coin_q, out_q, items=[bytes(R.SLH_SIG_LEN), b""]), [coin_q], 200, "ERR:INVALID_SIG")
    vec("pay_pq_empty_witness", pq_tx(coin_q, out_q, items=[]), [coin_q], 200, "ERR:INVALID_SIG")
    cb_q = (2_000_000, R.PAY_PQ, pq_pk, 100, 1)
    vec("pay_pq_coinbase_mature", pq_tx(cb_q, out_q), [cb_q], 280, "OK")
```

  `pq_tx` with `items=[]` builds a witness with zero items; if `build` or `ser_full` rejects that, construct the witness list directly the same way `pay_script_empty_witness` does.
  - `wallet_addr_vectors()`: add one version 3 address line for `pq_pk` in that file's format (read the function first; mirror the version 1 line).

Run: `python3 -I tests/vectors/gen/gen_vectors.py tests/vectors && git diff --stat tests/vectors`
Expected: `tx.hex`, `tx_validate.hex`, `wallet_addrs.hex` change; `slhdsa.hex` is byte-identical (deterministic). Note the new line counts for Task 5.

### Task 5: `PAY_PQ` in C; commit milestone 2

**Files:**
- Modify: `lib/rupx-core/include/rupx/tx.h:20`, `lib/rupx-core/tx.c:21`, `lib/rupx-core/block.c:141`, `lib/rupx-core/tx_validate.c:34-55,79`, `lib/rupx-core/CMakeLists.txt` (link `rupx-crypto` already; verify), `tests/unit/test_tx.c`, `tests/unit/test_tx_validate.c:108`, any test pinning `wallet_addrs.hex` or `tx.hex` counts, `src/rupx-cli/keys.{h,c}` (v3 decode/encode), `tests/fuzz` nothing new.

**Interfaces:**
- Produces (C): `RUPX_PAY_PQ = 0x03` in the output-type enum; `RUPX_DEST_PQ = 3` in `keys.h`; `int rupx_pqaddr_encode(rupx_net net, const uint8_t pk[32], char *out, size_t cap);` and `rupx_dest_decode` accepting version 3 (payload = PQ key; no curve check).

- [ ] **Step 1: Pin new counts (tests fail).** Update the `rupx_vectors_load(... "tx_validate.hex" ...)` expected count in `tests/unit/test_tx_validate.c:108` from 29 to 29 + 10 = 39, and likewise the `tx.hex` and `wallet_addrs.hex` counts wherever they are pinned (`grep -rn 'tx.hex\|wallet_addrs.hex' tests/unit tests/mcu`). Run `cmake --build build && ctest --test-dir build -R 'test_tx|wallet' --output-on-failure`.
Expected: FAIL (`OUTPUT_TYPE` for every `PAY_PQ` case).

- [ ] **Step 2: Output type.** `tx.h:20`:

```c
enum { RUPX_PAY_KEY = 0x00, RUPX_PAY_SCRIPT = 0x01, RUPX_NULL_DATA = 0x02, RUPX_PAY_PQ = 0x03 };
```

and update the `payload_len` comment to "32 for PAY_KEY / PAY_SCRIPT / PAY_PQ". In `tx.c` add `case RUPX_PAY_PQ:` under `case RUPX_PAY_SCRIPT:`. In `block.c:141`: `if (type == RUPX_PAY_KEY || type == RUPX_PAY_SCRIPT || type == RUPX_PAY_PQ) {`.

- [ ] **Step 3: Spending rule.** In `tx_validate.c`, add `#include "rupx/slhdsa.h"` and, in `rupx_tx_check_input`, between the `PAY_KEY` branch and the script `else`:

```c
    } else if (spent[i].type == RUPX_PAY_PQ) {
        const uint8_t *sig;
        size_t sig_len;
        if (in->n_items != 1 || rupx_tx_witness_item(tx, i, 0, &sig, &sig_len) != RUPX_OK ||
            sig_len != RUPX_SLHDSA_SIG_LEN || rupx_slhdsa_verify(spent[i].payload, sighash, 32, sig) != RUPX_OK)
            return RUPX_ERR_INVALID_SIG;
```

At line 79: `if (coins[i].type != RUPX_PAY_KEY && coins[i].type != RUPX_PAY_SCRIPT && coins[i].type != RUPX_PAY_PQ) return RUPX_ERR_OUTPUT_TYPE;`

Then grep every other branch on output type and decide each explicitly:

```bash
grep -rn -E "RUPX_PAY_(KEY|SCRIPT)|RUPX_NULL_DATA" lib src | grep -v "^lib/rupx-core/tx.h"
```

`src/rupxd/chainstate.c:543` and `src/rupxd/rpc.c:382` collect silent-payment input keys and must keep using only `PAY_KEY` (§9.2): leave them. Anything that stores or serializes coins (UTXO db, mempool) must accept type 3; read each hit and confirm.

- [ ] **Step 4: Version 3 addresses.** In `keys.h`: `enum { RUPX_DEST_SP = 0, RUPX_DEST_KEY = 1, RUPX_DEST_SCRIPT = 2, RUPX_DEST_PQ = 3 };`, the comment on `payload` gains "PQ: SLH-DSA key", and declare `rupx_pqaddr_encode`. In `keys.c`:

```c
int rupx_pqaddr_encode(rupx_net net, const uint8_t pk[32], char *out, size_t cap) {
    return encode_v(net, 3, pk, out, cap);
}
```

and in `rupx_dest_decode` accept `payload[0] == 3`: change `(payload[0] != 1 && payload[0] != 2)` to `(payload[0] < 1 || payload[0] > 3)`. Update the test that decodes `wallet_addrs.hex` to also check version 3 round-trips (find it with `grep -rn wallet_addrs tests/unit`).

- [ ] **Step 5: Senders must write the right type.** In `src/rupx-cli/send.c:127` and `src/rupx-cli/arrange_cmd.c:193`, the output type comes from the destination kind. Replace each ternary with a helper in `keys.c`:

```c
uint8_t rupx_dest_output_type(int kind) { /* §2.1 output type for a §7.4 address version (not SP) */
    return kind == RUPX_DEST_KEY ? RUPX_PAY_KEY : kind == RUPX_DEST_PQ ? RUPX_PAY_PQ : RUPX_PAY_SCRIPT;
}
```

declared in `keys.h` (include `rupx/tx.h` in `keys.c`). In `arrange_cmd.c:246`, also print version 3 addresses for `RUPX_PAY_PQ` outputs (mirror the `PAY_KEY` line with `rupx_pqaddr_encode`).

- [ ] **Step 6: Run** `cmake --build build && ctest --test-dir build -j6 --output-on-failure`. Expected: all pass, including the MCU host harness (it embeds `tx_validate.hex`, so PQ spends now run on devices too).

- [ ] **Step 7: Mutation check.** Change `sig_len != RUPX_SLHDSA_SIG_LEN` to `sig_len < RUPX_SLHDSA_SIG_LEN`; `touch`, rebuild; `pay_pq_long_sig` must FAIL. Revert, `touch`.

- [ ] **Step 8: Devices, full suites, coverage, commit.** Re-run the five MCU QEMU jobs (Task 3 Step 2 commands; `tx_validate.hex` grew by ten 8 KB transactions, so watch flash size on M0 and report if it no longer fits rather than dropping vectors). Run normal/ASan/UBSan (Task 3 Step 5), regenerate coverage (`python3 -I tests/docs/check_spec_coverage.py . --write`), tick T136 in `tasks.md`, then:

```bash
git add SPEC.md lib src tests docs/spec-coverage.md specs/001-rupx-protocol-v1/tasks.md
git commit -m "feat(consensus): PAY_PQ output type and version 3 addresses (T136)

```

---

## Milestone 3: the savings pocket

### Task 6: post-quantum keys from the 24 words (SPEC §9.5)

**Files:**
- Modify: `SPEC.md` (new §9.5), `tests/vectors/gen/rupx_ref.py`, `tests/vectors/gen/gen_vectors.py`, `src/rupx-cli/keys.{h,c}`, `tests/unit/test_mnemonic.c` (or the test that loads `wallet_keys.hex`; find with `grep -rn wallet_keys.hex tests/unit`)
- Create: `tests/vectors/pq_keys.hex` (generated)

**Interfaces:**
- Produces (Python): `R.pq_key(seed64, i) -> (pk32, sk64)`.
- Produces (C): `rupx_wallet_keys` gains `uint8_t seed[64];` (wiped by `rupx_keys_wipe`); `int rupx_keys_pq(const rupx_wallet_keys *k, uint32_t i, uint8_t pk[32], uint8_t sk[64]);`

- [ ] **Step 1: SPEC §9.5** (append after §9.4):

```markdown
### §9.5 Post-quantum savings keys

A wallet's post-quantum keys come from the same BIP39 seed (64 bytes, empty passphrase) as its
other keys, so the 24 words back them up too. Key `i` (u32, from 0):

    seed48 = first 48 bytes of ( H_"RUPX/pq-key"(seed || u32 LE i) || H_"RUPX/pq-key2"(seed || u32 LE i) )
    (pk, sk) = SLH-DSA keygen(seed48)    (§1.5; seed48 = SK.seed || SK.prf || PK.seed)

Each receive into savings uses the next unused `i` and pays a version 3 address (§7.4). A
restoring wallet derives keys in order and stops after 20 consecutive keys with no payment.

Vectors: `tests/vectors/pq_keys.hex` (name | seed[64] u32 LE i | pk[32] sk[64])
```

- [ ] **Step 2: Reference and vectors.** `rupx_ref.py`:

```python
def pq_key(seed, i):
    ib = i.to_bytes(4, "little")
    seed48 = (tagged_hash("RUPX/pq-key", seed + ib) + tagged_hash("RUPX/pq-key2", seed + ib))[:48]
    return slh_keygen(seed48)
```

`gen_vectors.py` (use the existing `wallet_key_vectors` mnemonic so the C test can derive the same seed from words; read that function first and reuse its mnemonic and `R.bip39_seed`):

```python
def pq_key_vectors(directory):
    lines = ["# pq_keys (SPEC.md §9.5): name | seed[64] u32 LE i | pk[32] sk[64]"]
    seed = R.bip39_seed(WALLET_TEST_MNEMONIC(directory))  # the mnemonic wallet_key_vectors uses
    for i in (0, 1, 19):
        pk, sk = R.pq_key(seed, i)
        lines.append(f"pq_key_{i} | {seed.hex()}{i.to_bytes(4, 'little').hex()} | {(pk + sk).hex()}")
    return lines
```

Replace `WALLET_TEST_MNEMONIC(directory)` with however `wallet_key_vectors` obtains its phrase (factor it into a small function if it is inline). Add `write(directory, "pq_keys.hex", pq_key_vectors(directory))` to `main`.

- [ ] **Step 3: Failing C test.** In the test file that covers `wallet_keys.hex`, add:

```c
static int check_pq(const rupx_vector *v, void *p) {
    uint8_t pk[32], sk[64];
    rupx_wallet_keys k;
    uint32_t i = (uint32_t)v->input[64] | (uint32_t)v->input[65] << 8 | (uint32_t)v->input[66] << 16 |
                 (uint32_t)v->input[67] << 24;
    (void)p;
    memset(&k, 0, sizeof k);
    memcpy(k.seed, v->input, 64);
    RUPX_CHECK_EQ_INT(rupx_keys_pq(&k, i, pk, sk), RUPX_OK);
    RUPX_CHECK(memcmp(pk, v->expected, 32) == 0 && memcmp(sk, v->expected + 32, 64) == 0);
    return 0;
}

RUPX_TEST(test_pq_keys) {
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/pq_keys.hex", check_pq, NULL), 3);
}
```

Run: build. Expected: FAIL (`seed` member and `rupx_keys_pq` missing).

- [ ] **Step 4: Implement.** `keys.h`: add `uint8_t seed[64]; /* BIP39 seed; §9.5 post-quantum keys derive from it */` to `rupx_wallet_keys` and declare `rupx_keys_pq`. `keys.c`, in `rupx_keys_from_entropy`, after `mnemonic_to_seed(...)`: `memcpy(k->seed, seed, 64);` (the local `seed` is still wiped). Add:

```c
#include "rupx/hash.h"
#include "rupx/slhdsa.h"

int rupx_keys_pq(const rupx_wallet_keys *k, uint32_t i, uint8_t pk[32], uint8_t sk[64]) {
    uint8_t msg[68], h[64];
    memcpy(msg, k->seed, 64);
    msg[64] = (uint8_t)i; msg[65] = (uint8_t)(i >> 8); msg[66] = (uint8_t)(i >> 16); msg[67] = (uint8_t)(i >> 24);
    rupx_tagged_hash("RUPX/pq-key", msg, sizeof msg, h);
    rupx_tagged_hash("RUPX/pq-key2", msg, sizeof msg, h + 32);
    rupx_slhdsa_keygen(h, pk, sk); /* first 48 bytes */
    memzero(msg, sizeof msg);
    memzero(h, sizeof h);
    return RUPX_OK;
}
```

Confirm `rupx_keys_wipe` zeroes the whole struct (it then covers `seed`); if it wipes field by field, add `seed`.

Run the test. Expected: PASS.

### Task 7: savings in the wallet file, scanner and balance

**Files:**
- Modify: `src/rupx-cli/wallet.h`, `src/rupx-cli/walletdb.c`, `src/rupx-cli/scan.c`, `src/rupx-cli/send.c` (`rupx_wallet_balance`), `src/rupx-cli/send.h`, `tests/unit/test_walletdb.c`

**Interfaces:**
- Produces (C):
  - `enum { …, RUPX_COIN_PQ = 4 };` For a `RUPX_COIN_PQ` coin, `x` holds the SLH-DSA public key and `tweak[0..3]` the key index (u32 LE). (`shortcut: reuses the tweak field for the index instead of a new field, so the coin record and file layout stay the same; upgrade if coins ever need both.`)
  - `rupx_wallet` gains `uint32_t pq_next;` (next unused index) and `uint8_t (*pq_pk)[32]; uint32_t n_pq;` (derived public keys 0 … n_pq−1, cached because keygen takes ~0.1–0.5 s).
  - `int rupx_wallet_pq_extend(rupx_wallet *w, uint32_t n);` derives and caches keys until `n_pq ≥ n`.
  - `int rupx_wallet_pq_find(const rupx_wallet *w, const uint8_t pk[32], uint32_t *i);` returns 1 if found.
  - `uint64_t rupx_wallet_balance(const rupx_wallet *w, uint32_t tip, int pocket, uint64_t *spendable, uint64_t *pending);` with `enum { RUPX_POCKET_SPENDING = 0, RUPX_POCKET_SAVINGS = 1 };` (savings = `RUPX_COIN_PQ` coins only). Every caller of the old signature passes `RUPX_POCKET_SPENDING`.

- [ ] **Step 1: Failing test** in `tests/unit/test_walletdb.c` (follow the file's existing round-trip test for setup and paths):

```c
RUPX_TEST(test_walletdb_savings_roundtrip) {
    rupx_wallet w, r;
    uint8_t entropy[32] = {7};
    rupx_wcoin *c;
    char path[256];
    uint32_t i;
    snprintf(path, sizeof path, "%s/pq.wallet", rupx_test_tmpdir());
    RUPX_CHECK_EQ_INT(rupx_wallet_init(&w, RUPX_NET_REGTEST, entropy, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_pq_extend(&w, 3), RUPX_OK);
    w.pq_next = 2;
    c = rupx_wallet_add_coin(&w);
    c->kind = RUPX_COIN_PQ; c->amount = 5000; c->tweak[0] = 1;
    memcpy(c->x, w.pq_pk[1], 32);
    RUPX_CHECK_EQ_INT(rupx_wallet_save(&w, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_wallet_load(&r, path, "pw"), RUPX_OK);
    RUPX_CHECK_EQ_INT(r.pq_next, 2);
    RUPX_CHECK_EQ_INT(r.n_pq, 3);
    RUPX_CHECK(rupx_wallet_pq_find(&r, w.pq_pk[2], &i) && i == 2);
    RUPX_CHECK_EQ_INT(r.coins[0].kind, RUPX_COIN_PQ);
    {
        uint64_t sp, pe;
        RUPX_CHECK_EQ_INT(rupx_wallet_balance(&r, 1000, RUPX_POCKET_SAVINGS, &sp, &pe), 5000);
        RUPX_CHECK_EQ_INT(rupx_wallet_balance(&r, 1000, RUPX_POCKET_SPENDING, &sp, &pe), 0);
    }
    rupx_wallet_free(&w);
    rupx_wallet_free(&r);
}
```

Use whatever temp-dir helper and net constant the file already uses (`grep -n tmp\|RUPX_NET tests/unit/test_walletdb.c`). Expected: FAIL to compile.

- [ ] **Step 2: Implement.**
  - `wallet.h`: the enum value, fields, prototypes above; `send.h`: the pocket enum and new `rupx_wallet_balance` signature.
  - `walletdb.c`: `rupx_wallet_pq_extend` (grow `pq_pk` with `realloc`, call `rupx_keys_pq` for each new index, wipe the secret key after each call); `rupx_wallet_pq_find` (linear scan); `rupx_wallet_free` frees `pq_pk`. Save: after the arrangements section, write a new trailing section `u32 pq_next || varint n_pq || pk[32] × n_pq` and add its size to `plaintext_size` (`4 + 10 + 32 * n_pq`). Load: after the arrangements block, `if (!r.err && rupx_reader_remaining(&r))` read the same; older files without it load with `pq_next = 0, n_pq = 0` (exactly how arrangements were added in v0.2).
  - `send.c` `rupx_wallet_balance`: skip coins whose pocket does not match (`(c->kind == RUPX_COIN_PQ) != (pocket == RUPX_POCKET_SAVINGS)`). Update every caller (`grep -rn rupx_wallet_balance src tests`).
  - `scan.c`, in step 2a's output loop, add:

```c
            } else if (o->type == RUPX_PAY_PQ && rupx_wallet_pq_find(w, o->payload, &pqi)) {
                rupx_wcoin *nc = add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_PQ, NULL, height, tx->is_coinbase);
                if (!nc) return RUPX_ERR_IO;
                nc->tweak[0] = (uint8_t)pqi; nc->tweak[1] = (uint8_t)(pqi >> 8);
                nc->tweak[2] = (uint8_t)(pqi >> 16); nc->tweak[3] = (uint8_t)(pqi >> 24);
                if (pqi >= w->pq_next) w->pq_next = pqi + 1;
                if (rupx_wallet_pq_extend(w, w->pq_next + 20)) return RUPX_ERR_IO; /* §9.5 gap of 20 */
                received += o->amount;
```

  Read `add_coin` first: if it returns `void`, change it to return the new coin (`rupx_wcoin *`) and adjust its callers; declare `uint32_t pqi;` at the top of the block. Before scanning starts (where the scan entry point loads the wallet), call `rupx_wallet_pq_extend(w, w->pq_next + 20)` so a restored wallet looks 20 keys ahead.

- [ ] **Step 3: Run** `cmake --build build && ctest --test-dir build -R 'walletdb|wallet' --output-on-failure`. Expected: PASS, including the old-file load test (a file saved without the new section must still load).

### Task 8: spending and moving savings; CLI; commit milestone 3

**Files:**
- Modify: `src/rupx-cli/send.{h,c}`, `src/rupx-cli/wallet_cmd.c`
- Create: `tests/integration/test_savings.sh`; register it wherever the other integration scripts are registered (`grep -rn test_offline.sh tests/CMakeLists.txt tests/integration/run_quickstart.sh`)

**Interfaces:**
- Produces (C): `rupx_wallet_send` gains `int pocket` as its last parameter. In `RUPX_POCKET_SAVINGS` mode it selects only `RUPX_COIN_PQ` coins, signs each input with `rupx_slhdsa_sign` (secret key from `rupx_keys_pq(&w->keys, index, …)`, wiped after use), sends change to a fresh savings key, and returns `RUPX_ERR_BAD_ADDRESS` if any recipient is a silent-payment address (§7.4: no Schnorr input). In `RUPX_POCKET_SPENDING` mode it never selects `RUPX_COIN_PQ` coins. Every existing caller passes `RUPX_POCKET_SPENDING`.
- CLI (JSON output like the existing commands):
  - `wallet savings` → `{"height":…,"savings":"<RUPX>","spendable":"<RUPX>","pending_out":"<RUPX>"}` (same printer as `balance`)
  - `wallet savingsaddress` → `{"key":"<hex>","address":"<v3 address>"}`, using index `pq_next`, then incrementing and saving it. Handle it in the no-sync block beside `address` (it needs no chain), extending the key cache first
  - `wallet tosavings <amount RUPX|all> [fee_rate]` → a spending-pocket send to a fresh savings address; prints the same JSON as `send`
  - `send <address> <amount> [fee_rate] --from savings` (top-level `send`, as in `test_payment.sh`) → savings spend; with `--offline` it fails with the message `savings payments are too big for offline QR or SMS (about 8 KB); send them online`

- [ ] **Step 1: Failing integration test** `tests/integration/test_savings.sh` (helpers from `tests/integration/common.sh`: `start_node`, `node`, `wallet <dir> <args…>`, `field`, `fail`; amounts print with 8 decimals):

```bash
#!/usr/bin/env bash
# T137: post-quantum savings end to end on regtest. Mine to spending, move to savings, spend from
# savings to a key address, refuse a silent-payment address and an offline export from savings,
# and find the savings again after restoring from the 24 words. Usage: test_savings.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

WORDS=$(wallet a wallet create | field words)
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 200 "$MINE" >/dev/null
SADDR=$(wallet a wallet savingsaddress | field address)
case "$SADDR" in rrupx1*) ;; *) fail "bad savings address $SADDR";; esac
[ "$(wallet a wallet savingsaddress | field address)" != "$SADDR" ] || fail "each savings address must be fresh"

wallet a wallet tosavings 50 >/dev/null
node generate 1 "$MINE" >/dev/null
wallet a wallet savings | grep -q '"savings":"50.00000000"' || fail "A savings should be 50: $(wallet a wallet savings)"

wallet b wallet create >/dev/null
KADDR=$(wallet b wallet keyaddress | field address)
wallet a send "$KADDR" 10 --from savings >/dev/null
node generate 1 "$MINE" >/dev/null
wallet b wallet balance | grep -q '"balance":"10.00000000"' || fail "B should hold 10: $(wallet b wallet balance)"
S=$(wallet a wallet savings | field savings)
awk -v s="$S" 'BEGIN { exit !(s > 39.9 && s < 40) }' || fail "A savings should be 40 minus the fee, got $S"

SP=$(wallet b wallet address | field address)
if wallet a send "$SP" 1 --from savings >"$WORK/out" 2>&1; then fail "savings to a silent-payment address must be refused"; fi
grep -q "silent-payment" "$WORK/out" || fail "refusal must say why: $(cat "$WORK/out")"
if wallet a send "$KADDR" 1 --from savings --offline >"$WORK/out" 2>&1; then fail "offline savings must be refused"; fi
grep -q "too big for offline" "$WORK/out" || fail "offline refusal must say why: $(cat "$WORK/out")"

wallet r wallet restore "$WORDS" >/dev/null
wallet r wallet savings | grep -q "\"savings\":\"$S\"" || fail "restored wallet must find savings $S: $(wallet r wallet savings)"
echo "savings OK: mine, move to savings, spend from savings, refusals, restore from words"
```

Register it by adding `test_savings` to the `foreach(it …)` list in `tests/CMakeLists.txt` (line ~54), and add `run 2 "test_savings.sh" tests/integration/test_savings.sh "$B"` to `tests/integration/run_quickstart.sh` after `test_payment.sh`. Make it executable (`chmod +x`).

Run: `tests/integration/test_savings.sh build`. Expected: FAIL (`savingsaddress` is not a command).

- [ ] **Step 2: Signing and selection in `send.c`.**
  - `size_bound` gains the PQ witness size: `+ n_pq_in * (3 + RUPX_SLHDSA_SIG_LEN)` (varint item count 1 byte, item length varint 3 bytes, the signature) replacing `1 + 1 + 64` for those inputs. Change its signature to `size_bound(size_t n_in, size_t n_pq_in, size_t n_out)` and pass 0 from the spending path.
  - Coin selection: skip coins whose kind does not match the pocket (same test as the balance).
  - Signing loop: for a `RUPX_COIN_PQ` input, `rupx_keys_pq(&w->keys, idx_from_tweak(c), pk, sk)`, `rupx_slhdsa_sign(sk, sighash_i, 32, sigbuf)`, write the witness item, `memzero(sk, 64)`. The witness buffer must hold 7,856 bytes per PQ input: allocate it on the heap (this is wallet code, not consensus) sized from `size_bound`.
  - Savings change: if change ≥ `RUPX_DUST`, pay it to `pq_pk[pq_next]` as `RUPX_PAY_PQ`, then `pq_next++` and `rupx_wallet_pq_extend(w, pq_next + 20)`.
  - Recipient check in savings mode: any `RUPX_DEST_SP` → `RUPX_ERR_BAD_ADDRESS`.
  - Spending mode is otherwise unchanged; `RUPX_MAX_SEND_INPUTS` still applies.

- [ ] **Step 3: Commands in `wallet_cmd.c`.** Add `savings`, `savingsaddress` and `tosavings` beside `balance`/`address` (lines ~168–200), and parse `--from savings` in the `send` handler (line ~363), passing the pocket through. `savingsaddress` must save the wallet after incrementing `pq_next` (and extend the cache). `tosavings all` sends the spendable spending balance minus the fee. Map `RUPX_ERR_BAD_ADDRESS` in savings mode to the message `savings cannot pay a silent-payment address; ask for a key (rupx1q…) or savings address`, and `--offline` with `--from savings` to the offline message above, before any signing. Add the new commands to the CLI help text.

- [ ] **Step 4: Run** `tests/integration/test_savings.sh build`, then the whole suite. Expected: `savings OK` and 0 failures.

- [ ] **Step 5: Android design note.** In `docs/superpowers/specs/2026-12-01-android-wallet-design.md`, milestone 3 becomes "Send, offline payment, relay, and the savings pocket (post-quantum savings design, 2026-12-05): a savings card, a 'Move to savings' button and an optional amount above which it suggests moving"; add "Savings" to the Home screen description.

- [ ] **Step 6: Full suites, coverage, commit.** Normal/ASan/UBSan (Task 3 Step 5); `python3 -I tests/docs/check_spec_coverage.py . --write`; tick T137; then:

```bash
git add SPEC.md src tests docs specs/001-rupx-protocol-v1/tasks.md
git commit -m "feat(wallet): post-quantum savings pocket (T137)

Keys from the same 24 words (SPEC §9.5); savings, savingsaddress, tosavings, send --from savings.

```

---

## Milestone 4: release signing and documents

### Task 9: hash-based release signing

**Files:**
- Create: `contrib/release/rupx-sign.c`
- Modify: the CMake file that builds `contrib/` tools (find where `contrib/genesis/make_genesis.c` is built and mirror it), `contrib/release/attest.sh`, `contrib/release/verify-sigs.sh`, `contrib/release/allowed_signers` (header comment), `tests/integration/test_release_sigs.sh`, `docs/` pages that mention `ssh-keygen` for releases (`grep -rn ssh-keygen docs contrib README* specs`)

**Interfaces:**
- `rupx-sign keygen <secret key file>` → writes 64 bytes hex (mode 0600, refuses to overwrite) from 48 bytes of `/dev/urandom`; prints the 64-hex-digit public key.
- `rupx-sign sign <secret key file> <file> <sig out>` → signs `H_"RUPX/release"(file contents)` (32 bytes); writes the 7,856-byte signature as hex.
- `rupx-sign verify <public key hex> <file> <sig file>` → exit 0 and `good` if valid, exit 1 and `BAD` otherwise.
- `allowed_signers` lines: `<name> <public key hex>`.

- [ ] **Step 1: Rewrite the test first.** In `test_release_sigs.sh`, replace the `ssh-keygen` lines with:

```bash
SIGN="${1:-build}/contrib/release/rupx-sign"   # path as built; adjust to the real build output
for n in alice bob carol dave; do "$SIGN" keygen "$WORK/$n" > "$WORK/$n.pub"; done
for n in alice bob carol; do echo "$n $(cat "$WORK/$n.pub")"; done > "$WORK/allowed"
echo "eve $(cat "$WORK/alice.pub")" >> "$WORK/allowed"
```

Keep every assertion below it unchanged (they test policy, not the signature format). Update the usage line: the build directory is now used. Run it: FAIL (no `rupx-sign`).

- [ ] **Step 2: The tool** `contrib/release/rupx-sign.c` (host tool; may use stdio):

```c
/* Release signing with SLH-DSA-SHA2-128s (SPEC.md §1.5), replacing OpenSSH keys (FR-031, T138).
 *   rupx-sign keygen <secret key file>          prints the public key (hex)
 *   rupx-sign sign <secret key file> <file> <signature out>
 *   rupx-sign verify <public key hex> <file> <signature file>
 * Signs H_"RUPX/release"(file); keys and signatures are hex text. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/slhdsa.h"

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static int unhex(const char *s, uint8_t *out, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        int a = hexval(s[2 * i]), b = a < 0 ? -1 : hexval(s[2 * i + 1]);
        if (b < 0) return 0;
        out[i] = (uint8_t)(a << 4 | b);
    }
    return s[2 * n] == 0 || s[2 * n] == '\n';
}

static int read_hex_file(const char *path, uint8_t *out, size_t n) {
    static char buf[2 * RUPX_SLHDSA_SIG_LEN + 4];
    FILE *f = fopen(path, "r");
    size_t got = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    if (f) fclose(f);
    buf[got] = 0;
    return got >= 2 * n && unhex(buf, out, n);
}

static void write_hex(FILE *f, const uint8_t *p, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) fprintf(f, "%02x", p[i]);
    fputc('\n', f);
}

static int file_hash(const char *path, uint8_t h[32]) {
    rupx_sha256_ctx c;
    uint8_t buf[65536];
    size_t n;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    rupx_sha256_init_tagged(&c, "RUPX/release");
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) rupx_sha256_write(&c, buf, n);
    fclose(f);
    rupx_sha256_final(&c, h);
    return 1;
}

int main(int argc, char **argv) {
    static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
    uint8_t sk[64], pk[32], seed[48], h[32];
    if (argc == 3 && strcmp(argv[1], "keygen") == 0) {
        FILE *r = fopen("/dev/urandom", "rb"), *o;
        int fd;
        if (!r || fread(seed, 1, 48, r) != 48) return 2;
        fclose(r);
        rupx_slhdsa_keygen(seed, pk, sk);
        if ((fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600)) < 0 || !(o = fdopen(fd, "w"))) {
            fprintf(stderr, "cannot create %s (it must not exist)\n", argv[2]);
            return 2;
        }
        write_hex(o, sk, 64);
        fclose(o);
        write_hex(stdout, pk, 32);
        memset(sk, 0, sizeof sk);
        memset(seed, 0, sizeof seed);
        return 0;
    }
    if (argc == 5 && strcmp(argv[1], "sign") == 0) {
        FILE *o;
        if (!read_hex_file(argv[2], sk, 64) || !file_hash(argv[3], h)) { fprintf(stderr, "cannot read key or file\n"); return 2; }
        rupx_slhdsa_sign(sk, h, 32, sig);
        memset(sk, 0, sizeof sk);
        if (!(o = fopen(argv[4], "w"))) return 2;
        write_hex(o, sig, sizeof sig);
        return fclose(o) == 0 ? 0 : 2;
    }
    if (argc == 5 && strcmp(argv[1], "verify") == 0) {
        if (!unhex(argv[2], pk, 32) || !file_hash(argv[3], h) || !read_hex_file(argv[4], sig, sizeof sig) ||
            rupx_slhdsa_verify(pk, h, 32, sig) != RUPX_OK) {
            puts("BAD");
            return 1;
        }
        puts("good");
        return 0;
    }
    fprintf(stderr, "usage: rupx-sign keygen <key> | sign <key> <file> <sig> | verify <pubhex> <file> <sig>\n");
    return 2;
}
```

Build it like `make_genesis` (linked to `rupx-crypto`).

- [ ] **Step 3: Scripts.**
  - `attest.sh`: argument 2 becomes "your rupx-sign secret key file"; replace the `ssh-keygen -Y sign` and `mv` lines with `"$RUPX_SIGN" sign "$KEY" SHA256SUMS "sigs/$NAME.sig"`, where `RUPX_SIGN="${RUPX_SIGN:-rupx-sign}"` is set near the top (tests export it).
  - `verify-sigs.sh`: `key=$(awk -v n="$name" '!/^#/ && $1 == n { print $2 }' "$ALLOWED" | head -1)` and replace the `ssh-keygen -Y verify …` condition with `"$RUPX_SIGN" verify "$key" SHA256SUMS "$sig" >/dev/null 2>&1`.
  - `allowed_signers` header: format becomes `<name> <SLH-DSA public key, 64 hex digits>` and "make a key with `rupx-sign keygen <file>`".
  - In `test_release_sigs.sh`, `export RUPX_SIGN="$SIGN"` before the first attest.

Run: `tests/integration/test_release_sigs.sh build`. Expected: `release signatures OK: …`. Then `grep -rn ssh-keygen contrib docs specs` and update every remaining reference.

### Task 10: rationale, checklist, coverage; commit milestone 4

**Files:**
- Modify: `docs/shariah-rationale.md`, `docs/review-checklist.md`, `docs/spec-coverage.md` (regenerated), `specs/001-rupx-protocol-v1/tasks.md`

- [ ] **Step 1: Rationale.** Read `docs/shariah-rationale.md` for its section style and the `rationale_complete` test's rule (which SPEC sections need a section). Add a section covering §1.5 (SLH-DSA), §2.7 `PAY_PQ` and §9.5, arguing:
  - **Protecting property (hifz al-mal).** Offering a way to hold coins that a quantum computer or new attack on elliptic curves cannot take protects owners' property; it adds no yield, no chance and no outside data.
  - **No confiscation.** Schnorr coins stay spendable exactly as before. This change freezes and retires nothing. Any future rule that limited old coins would be a separate soft fork with its own rationale and its own debate, never part of this one.
  - **Clarity (no gharar).** The full algorithm is fixed by reference to FIPS 205 with exact parameters, and the costs (≈ 8 KB per spend, higher fees, no offline QR) are stated to users in the wallet before they move money.
  - **Principle VI.** A standard payment still fits one QR code and two SMS; savings spends are bigger by design and are never the only way to pay.
  Run `ctest --test-dir build -R rationale_complete --output-on-failure`. Expected: PASS.

- [ ] **Step 2: Checklist.** In `docs/review-checklist.md`, under V, extend E1's harness list with "SLH-DSA verify"; under VI, add the note "(savings spends are larger by design; see the post-quantum section of the Shariah rationale)". Under "Review run", add a dated line: "<today's date> Phase 11: automated 0 problems; manual items unchanged; SLH-DSA added to the T133 audit scope."

- [ ] **Step 3: Tasks.** Tick T138; mark the Phase 11 heading complete.

- [ ] **Step 4: Full suites, quickstart, commit.** Normal/ASan/UBSan (Task 3 Step 5), then `tests/integration/run_quickstart.sh build` (with the toolchain `PATH` as in that script): every row PASS or SKIP as before, plus the new savings test if you registered it there. Regenerate coverage. Then:

```bash
git add contrib docs tests specs/001-rupx-protocol-v1/tasks.md
git commit -m "feat(release): SLH-DSA release signing; Shariah rationale for post-quantum savings (T138)

```

---

## Done when

- `python3 -I tests/vectors/gen/test_ref_slhdsa.py <acvp dir>` passed every NIST SHA2-128s case (recorded in the milestone 1 commit message).
- All suites green under normal, ASan and UBSan; five MCU QEMU jobs pass with PQ vectors.
- `test_savings.sh` and `test_release_sigs.sh` pass.
- `check_constitution.py` and `spec_coverage` report 0 problems.
- Four commits (T135–T138), and nothing was pushed.
