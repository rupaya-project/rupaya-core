#!/usr/bin/env python3
"""T116: keep docs/shariah-rationale.md honest (constitution, Principle II).

Fails if a consensus section of SPEC.md (§1-§5 subsections) is missing from the rule table, or
if the table names a code file, test file, vector file, vector name or function that does not
exist. Usage: check_rationale.py [repo root]
"""
import fnmatch
import glob
import os
import re
import sys

root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..")
spec = open(os.path.join(root, "SPEC.md"), encoding="utf-8").read()
doc = open(os.path.join(root, "docs", "shariah-rationale.md"), encoding="utf-8").read()
problems = []

sections = set(re.findall(r"^### §([1-5]\.\d+)", spec, re.M))
rows = [l for l in doc.splitlines() if l.startswith("| §")]
covered = set()
for row in rows:
    first = row.split("|")[1]
    for a, b in re.findall(r"§(\d+\.\d+)(?:\s*[–-]\s*§(\d+\.\d+))?", first):
        covered.add(a)
        if b:  # a range such as §2.4–§2.5
            maj, lo, hi = a.split(".")[0], int(a.split(".")[1]), int(b.split(".")[1])
            covered.update(f"{maj}.{k}" for k in range(lo, hi + 1))
for s in sorted(sections - covered, key=lambda x: [int(p) for p in x.split(".")]):
    problems.append(f"SPEC.md §{s} is not in the rule table")

vector_names = {}


def names_in(path):
    if path not in vector_names:
        with open(path, encoding="utf-8") as f:
            vector_names[path] = [l.split("|")[0].strip() for l in f if "|" in l and not l.startswith("#")]
    return vector_names[path]


for row in rows:
    cells = row.split("|")[3:5]  # "Enforced by" and "Tested by"
    for cell in cells:
        last_dir = ""
        # each mention: `path` optionally followed by (`name`, `name`)
        for path, paren in re.findall(r"`([^`]+\.(?:c|h|py|sh|hex))`(?:\s*\(([^)]*)\))?", cell):
            if "/" not in path:
                path = os.path.join(last_dir, path)
            last_dir = os.path.dirname(path)
            full = os.path.join(root, path)
            if "*" in path:  # e.g. tests/vectors/script_*.hex: at least one file must match
                if not glob.glob(full):
                    problems.append(f"nothing matches {path}")
                continue
            if not os.path.exists(full):
                problems.append(f"{path} (cited for '{row.split('|')[1].strip()[:40]}') does not exist")
                continue
            for name in re.findall(r"`([^`]+)`", paren or ""):
                if path.endswith(".hex"):
                    if not any(fnmatch.fnmatch(n, name) for n in names_in(full)):
                        problems.append(f"no vector '{name}' in {path}")
                elif name not in open(full, encoding="utf-8").read():
                    problems.append(f"'{name}' not found in {path}")

for p in problems:
    print("FAIL:", p)
print(f"rationale: {len(sections)} consensus sections, {len(rows)} rules, {len(problems)} problems")
sys.exit(1 if problems else 0)
