#!/usr/bin/env python3
"""T128: the machine-checkable half of docs/review-checklist.md (constitution compliance).

Each check names the checklist item it enforces. Fails, listing why, if any is broken.
Usage: check_constitution.py [repo root]
"""
import glob
import os
import re
import sys

root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..")
problems = []


def files(*patterns):
    out = []
    for p in patterns:
        out += glob.glob(os.path.join(root, p), recursive=True)
    return sorted(set(out))


def read(p):
    return open(p, encoding="utf-8", errors="replace").read()


def rel(p):
    return os.path.relpath(p, root)


def code_lines(p):
    """(line number, text) with comments and string literals blanked, so prose like
    "no checkpoints" in a comment does not count."""
    src = read(p)
    src = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    src = re.sub(r'"(?:\\.|[^"\\])*"', '""', src)
    return list(enumerate(src.splitlines(), 1))


CONSENSUS = files("lib/rupx-core/*.c", "lib/rupx-core/include/rupx/*.h", "lib/rupx-vm/*.c", "lib/rupx-vm/include/rupx/*.h")
HOST_ONLY = {"lib/rupx-core/assemble.c"}  # block assembly for miners; excluded from the MCU build
NODE = files("lib/**/*.c", "lib/**/*.h", "src/**/*.c", "src/**/*.h")
NODE = [p for p in NODE if "/third_party/" not in p and "/vendor/" not in p]

# A1 (Principle I): no checkpoints, assume-valid, alert or admin keys, freezes or blacklists.
FORBIDDEN = re.compile(r"checkpoint|assume_?valid|alert_?key|admin_?key|master_?key|blacklist|"
                       r"denylist|freeze|frozen|pause_?chain|revers(e|al)_?tx|kill_?switch", re.I)
for p in NODE:
    for n, line in code_lines(p):
        if FORBIDDEN.search(line):
            problems.append(f"A1 {rel(p)}:{n}: control-point identifier: {line.strip()[:80]}")

# A2 (Principle I): no consensus or discovery dependency on DNS.
for p in NODE:
    for n, line in code_lines(p):
        if re.search(r"\b(getaddrinfo|gethostbyname2?|res_n?query|res_search|dns_)\w*\s*\(", line):
            problems.append(f"A2 {rel(p)}:{n}: DNS lookup")

# A3 (Principle I): no hard-coded keys or hashes that could grant authority, in core, VM or node.
for p in files("lib/rupx-core/**/*.[ch]", "lib/rupx-vm/**/*.[ch]", "src/rupxd/*.[ch]"):
    src = read(p)
    if re.search(r'"[0-9a-fA-F]{64,66}"', src) or re.search(r"(0x[0-9a-fA-F]{2}\s*,\s*){31}0x[0-9a-fA-F]{2}", src):
        problems.append(f"A3 {rel(p)}: a 32-byte constant: if it is a key or checkpoint hash, remove it; "
                        "if it is a test or a public constant, move it to tests or document it here")

# B1 (Principle IV): consensus code is pure C99: no I/O, clock, randomness, environment or heap.
IMPURE_INC = re.compile(r"#\s*include\s*<(stdio|stdlib|unistd|fcntl|time|pthread|signal|sys/[\w/]+|"
                        r"netinet/\w+|arpa/\w+|dirent|errno)\.h>")
IMPURE_CALL = re.compile(r"\b(malloc|calloc|realloc|free|time|clock|rand|random|arc4random|getenv|"
                         r"fopen|fread|fwrite|printf|fprintf|puts|exit|abort|getrandom)\s*\(")
for p in CONSENSUS:
    if rel(p) in HOST_ONLY:
        continue
    for n, line in code_lines(p):
        if IMPURE_INC.search(read(p).splitlines()[n - 1]) or IMPURE_CALL.search(line):
            problems.append(f"B1 {rel(p)}:{n}: impure in consensus code: {line.strip()[:80]}")

# B2 (Workflow): rupx-core and rupx-vm never depend on transport, node or wallet code.
for p in files("lib/rupx-core/CMakeLists.txt", "lib/rupx-vm/CMakeLists.txt"):
    if re.search(r"rupx-transport|rupxd|rupx-wallet|rupx-pow", read(p)):
        problems.append(f"B2 {rel(p)}: consensus library links non-consensus code")
for p in CONSENSUS:
    for line in read(p).splitlines():
        m = re.match(r'\s*#\s*include\s*"([^"]+)"', line)
        if m and not re.match(r"rupx/(encoding|hash|schnorr|slhdsa|u256|error|tx|block|consensus|chain|vm|num|"
                              r"opcodes|sighash|tx_validate|utxo_view|versionbits|merkle|limits)\.h$|^[\w]+\.h$",
                              m.group(1)):
            problems.append(f"B2 {rel(p)}: includes {m.group(1)}")

# C1 (Principle II): the opcode set is frozen. A new opcode fails here until a reviewer checks it
# creates no value, pays no yield, reads no oracle and uses no randomness, then adds it below.
REVIEWED_OPCODES = set("""
OP_0 OP_0NOTEQUAL OP_1 OP_16 OP_1NEGATE OP_ADD OP_BOOLAND OP_BOOLOR OP_CHECKLOCKTIMEVERIFY
OP_CHECKSEQUENCEVERIFY OP_CHECKSIG OP_CHECKSIGADD OP_CHECKSIGVERIFY OP_DEPTH OP_DROP OP_DUP
OP_ELSE OP_ENDIF OP_EQUAL OP_EQUALVERIFY OP_FROMALTSTACK OP_GREATERTHAN OP_HASH256 OP_IF
OP_LESSTHAN OP_MAX OP_MIN OP_NIP OP_NOT OP_NOTIF OP_NUMEQUAL OP_NUMEQUALVERIFY OP_OVER OP_PICK
OP_PUSHDATA1 OP_PUSHDATA2 OP_RETURN OP_ROT OP_SHA256 OP_SIZE OP_SUB OP_SUCCESS OP_SWAP
OP_TOALTSTACK OP_VERIFY OP_WITHIN
""".split())
spec = read(os.path.join(root, "SPEC.md"))
for op in sorted(set(re.findall(r"\bOP_[A-Z0-9_]+[A-Z0-9]\b", spec)) - REVIEWED_OPCODES):
    problems.append(f"C1 SPEC.md defines {op}, which is not in the reviewed opcode list")
# The VM's only output is pass/fail: it cannot write outputs, amounts or state.
vm_h = read(os.path.join(root, "lib/rupx-vm/include/rupx/vm.h"))
if re.search(r"rupx_txout\s*\*(?!\s*const)|uint64_t\s*\*\s*amount", vm_h):
    problems.append("C1 lib/rupx-vm/include/rupx/vm.h: the VM API can write outputs or amounts")

# D1 (Principle III): the supply-cap test exists, is registered, and CI requires it.
if not os.path.exists(os.path.join(root, "tests/unit/supply_cap.c")):
    problems.append("D1 tests/unit/supply_cap.c is missing")
if "supply_cap" not in read(os.path.join(root, "tests/CMakeLists.txt")):
    problems.append("D1 supply_cap is not registered with CTest")
ci = os.path.join(root, ".github/workflows/ci.yml")
if not os.path.exists(ci) or "supply_cap" not in read(ci):
    problems.append("D1 CI does not require supply_cap")

# D2 (Principle III): genesis is unspendable, by vector.
if "spend_genesis_coinbase" not in read(os.path.join(root, "tests/vectors/tx_validate.hex")):
    problems.append("D2 tests/vectors/tx_validate.hex has no spend_genesis_coinbase vector")

# E1 (Principle V): every parser of untrusted bytes has a fuzz harness.
for h in ["fuzz_tx", "fuzz_block", "fuzz_script", "fuzz_envelope", "fuzz_auxpow", "fuzz_pst", "fuzz_address", "fuzz_slhdsa"]:
    if not os.path.exists(os.path.join(root, "tests/fuzz", h + ".c")):
        problems.append(f"E1 tests/fuzz/{h}.c is missing")
if not os.path.exists(ci) or "fuzz" not in read(ci) or "mcu" not in read(ci) or "sanitize" not in read(
        os.path.join(root, "CMakePresets.json")):
    problems.append("E1 CI lacks fuzz, MCU or sanitizer jobs")

# E2 (Principle V): partition and double-spend simulations exist.
for s in ["partition", "double"]:
    if not files(f"tests/sim/scenarios/*{s}*.c"):
        problems.append(f"E2 no tests/sim/scenarios/*{s}*.c")

for p in problems:
    print("PROBLEM:", p)
print(f"constitution: {len(problems)} problems")
sys.exit(1 if problems else 0)
