#!/usr/bin/env python3
"""T127: SPEC.md against the tests. Fails (and lists why) unless

1. every vector file in tests/vectors/ is named in SPEC.md,
2. every vector file is loaded by a unit test that pins its exact vector count (so a vector
   cannot silently disappear), and
3. every error name SPEC.md defines is expected by a vector (`ERR:<name>`) or by a test
   (`RUPX_ERR_<name>`), and
4. every SPEC.md chapter names at least one vector file or test.

With --write it regenerates the tables in docs/spec-coverage.md; without, it also fails if that
file is out of date. Usage: check_spec_coverage.py [repo root] [--write]
"""
import glob
import os
import re
import sys

args = [a for a in sys.argv[1:] if not a.startswith("--")]
root = args[0] if args else os.path.join(os.path.dirname(__file__), "..", "..")
write = "--write" in sys.argv
spec = open(os.path.join(root, "SPEC.md"), encoding="utf-8").read()
err_h = open(os.path.join(root, "lib/rupx-crypto/include/rupx/error.h"), encoding="utf-8").read()
DOC = os.path.join(root, "docs", "spec-coverage.md")
HARNESS = {"selftest.hex", "selftest_bad.hex"}  # vectors for the vector loader itself
problems = []


def read(path):
    return open(path, encoding="utf-8", errors="replace").read()


tests = {os.path.relpath(p, root): read(p)
         for p in glob.glob(os.path.join(root, "tests/**/*.[ch]"), recursive=True)
         + glob.glob(os.path.join(root, "tests/**/*.sh"), recursive=True)
         + glob.glob(os.path.join(root, "tests/**/*.py"), recursive=True)
         if "/gen/" not in p}
vec_text = {os.path.basename(p): read(p) for p in glob.glob(os.path.join(root, "tests/vectors/*.hex"))}


def n_vectors(text):
    return sum(1 for l in text.splitlines() if "|" in l and not l.startswith("#"))


# SPEC chapters and their sections, to say where each file is named.
chapters = [(m.group(1), m.start()) for m in re.finditer(r"^#{2,3} §([\d.]+)", spec, re.M)]


def section_at(pos):
    sec = None
    for s, start in chapters:
        if start <= pos:
            sec = s
    return sec


def spec_mentions(name):
    """Sections naming this vector file, directly or through a brace pattern such as script_{a,b}.hex."""
    found = []
    for m in re.finditer(r"tests/vectors/([\w{},]+)\.hex", spec):
        pat = m.group(1)
        brace = re.match(r"(\w*)\{([\w,]+)\}(\w*)", pat)
        names = [brace.group(1) + x + brace.group(3) for x in brace.group(2).split(",")] if brace else [pat]
        if name[:-4] in names:
            found.append("§" + section_at(m.start()))
    return sorted(set(found), key=lambda s: [int(x) for x in s[1:].split(".")])


# 1-2: vector files
rows = []
for name in sorted(vec_text):
    if name in HARNESS:
        continue
    n = n_vectors(vec_text[name])
    where = spec_mentions(name)
    if not where:
        problems.append(f"{name} is not named in SPEC.md")
    loaders, pinned = [], False
    for path, src in tests.items():
        if name not in src and not (name.startswith("script_") and "script_%s.hex" in src):
            continue
        if path.startswith("tests/unit/"):
            loaders.append(path)
        # exact count pinned: rupx_vectors_load(... "/name", cb, ctx), N)
        m = re.search(r'"/' + re.escape(name) + r'",[^;]*?\),\s*(\d+)\)', src)
        if m:
            if int(m.group(1)) != n:
                problems.append(f"{path} expects {m.group(1)} vectors in {name}; the file has {n}")
            pinned = True
        elif name.startswith("script_") and "script_%s.hex" in src:
            total = sum(n_vectors(t) for k, t in vec_text.items() if k.startswith("script_"))
            m = re.search(r"CHECK_EQ_INT\(c\.total,\s*(\d+)\)", src)
            if m and int(m.group(1)) == total:
                pinned = True
            elif m:
                problems.append(f"{path} expects {m.group(1)} script vectors; the files have {total}")
    if not loaders:
        problems.append(f"{name} is not loaded by any unit test")
    elif not pinned:
        problems.append(f"{name}: no test pins its vector count")
    rows.append(f"| `{name}` | {n} | {', '.join(where) or '—'} | {', '.join(f'`{l}`' for l in sorted(loaders)) or '—'} |")

# 3: error names
codes = list(dict.fromkeys(re.findall(r"^\s*RUPX_ERR_([A-Z0-9_]+)\b", err_h, re.M)))
all_vec = "".join(vec_text.values())
err_rows = []
for c in codes:
    m = re.search(r"`" + c + r"`", spec)
    if not m:
        continue  # an implementation error (I/O, wallet, mempool), not a SPEC rule
    nv = len(re.findall(r"ERR:" + c + r"\b", all_vec))
    by = sorted(p for p, src in tests.items() if re.search(r"RUPX_ERR_" + c + r"\b", src) and p.startswith("tests/unit"))
    if nv == 0 and not by:
        problems.append(f"SPEC.md error {c} is expected by no vector and no unit test")
    err_rows.append(f"| `{c}` | §{section_at(m.start())} | {nv or '—'} | {', '.join(f'`{os.path.basename(b)}`' for b in by) or '—'} |")

# 4: chapters
for ch in sorted({s.split(".")[0] for s, _ in chapters}, key=int):
    start = next(p for s, p in chapters if s == ch)
    nxt = [p for s, p in chapters if s.split(".")[0] == str(int(ch) + 1)]
    body = spec[start:nxt[0] if nxt else len(spec)]
    if not re.search(r"tests/(vectors|unit|sim|integration)/", body):
        problems.append(f"SPEC.md §{ch} names no vector file or test")

table = ("<!-- generated by tests/docs/check_spec_coverage.py --write; do not edit -->\n\n"
         "### Vector files\n\n| File | Vectors | Named in SPEC.md | Loaded by |\n|---|---|---|---|\n"
         + "\n".join(rows)
         + "\n\n### Error names\n\nEvery rejection SPEC.md names, with how many vectors expect it and which unit tests"
           " check it directly.\n\n| Error | Defined in | Vectors | Unit tests |\n|---|---|---|---|\n"
         + "\n".join(err_rows) + "\n\n<!-- end generated -->")

doc = read(DOC) if os.path.exists(DOC) else ""
start, end = doc.find("<!-- generated"), doc.find("<!-- end generated -->")
if write:
    if start < 0:
        sys.exit("docs/spec-coverage.md has no generated block")
    open(DOC, "w", encoding="utf-8").write(doc[:start] + table + doc[end + len("<!-- end generated -->"):])
elif start < 0 or doc[start:end + len("<!-- end generated -->")] != table:
    problems.append("docs/spec-coverage.md is out of date: run tests/docs/check_spec_coverage.py --write")

for p in problems:
    print("PROBLEM:", p)
print(f"spec coverage: {len(rows)} vector files, {sum(n_vectors(vec_text[r.split('`')[1]]) for r in rows)} vectors, "
      f"{len(err_rows)} SPEC error names, {len(problems)} problems")
sys.exit(1 if problems else 0)
