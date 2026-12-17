"""Facts the site states, computed from the repo so they cannot drift.

Pure functions only: no file reads here. build.py reads the files and passes text in.
"""
import re

COIN = 10**8                 # paisa per RUPX (constitution: 1 RUPX = 10^8 paisa)
MINT_BLOCKS = 525_600        # SPEC.md §5.1: heights 1..525,600 pay a subsidy
SUBSIDY = 19_025_875_190     # SPEC.md §5.1: paisa per block in the mint window
FINAL_BONUS = 136_000        # SPEC.md §5.1: extra paisa at h = 525,600
TOTAL_SUPPLY = 10**16        # SPEC.md §5.1: exactly 100,000,000 RUPX
BLOCK_SECONDS = 120          # 2-minute target blocks


def _height(h):
    if isinstance(h, bool) or not isinstance(h, int) or h < 0:
        raise ValueError(f"height must be a non-negative integer, got {h!r}")
    return h


def subsidy(h):
    """New paisa created by the block at height h (SPEC.md §5.1)."""
    h = _height(h)
    if h == 0 or h > MINT_BLOCKS:
        return 0
    return SUBSIDY + (FINAL_BONUS if h == MINT_BLOCKS else 0)


def issued(h):
    """Total paisa ever created up to and including height h."""
    h = _height(h)
    n = min(h, MINT_BLOCKS)
    return n * SUBSIDY + (FINAL_BONUS if h >= MINT_BLOCKS else 0)


def fmt_rupx(paisa, decimals=8):
    """Exact decimal RUPX from integer paisa, with thousands separators. No floats."""
    whole, frac = divmod(paisa, COIN)
    s = f"{whole:,}"
    if decimals:
        s += "." + f"{frac:08d}"[:decimals]
    return s


# ---- tasks.md -------------------------------------------------------------

PHASE_RE = re.compile(r"^## (Phase (\d+)):\s*(.*?)\s*$")
# Anything with a checkbox and a T-number; a line matching this but not TASK_RE is a typo.
LOOSE_TASK_RE = re.compile(r"^\s*[-*+]\s*\[[^\]]*\]\s*T\d{3}\b")
TASK_RE = re.compile(r"^- \[([ xX])\] (T\d{3})\b\s*(.*?)\s*$")
NOTE_RE = re.compile(r"^\s{2,}- (.*?)\s*$")
TAG_RE = re.compile(r"\[(?:P|US\d+)\]\s*")


def parse_tasks(text):
    """Phases in file order, each {id, number, title, tasks: [{id, done, text, notes}]}.

    A task is a top-level `- [ ]` or `- [x]` line (either case of x) with a T-number.
    Indented `  - ...` lines after a task are its notes. A line with a checkbox and a T-number that
    is not a task (indented, starred, `[]`) is refused, so no task drops out of the count unseen.
    """
    phases, phase, task = [], None, None
    for line in text.splitlines():
        m = PHASE_RE.match(line)
        if m:
            title = re.sub(r"\s*\S*\s*MVP$", "", m.group(3)).strip()
            phase = {"id": m.group(1), "number": int(m.group(2)), "title": title, "tasks": []}
            phases.append(phase)
            task = None
            continue
        m = TASK_RE.match(line)
        if m:
            if phase is None:
                raise ValueError(f"task {m.group(2)} appears before any phase heading")
            task = {"id": m.group(2), "done": m.group(1) != " ",
                    "text": TAG_RE.sub("", m.group(3)), "notes": []}
            phase["tasks"].append(task)
            continue
        if LOOSE_TASK_RE.match(line):
            raise ValueError(f"tasks.md line looks like a task but is not one: {line.strip()!r}")
        m = NOTE_RE.match(line)
        if m and task is not None:
            task["notes"].append(m.group(1))
            continue
        if line.strip() and not line.startswith(" "):
            task = None
    ids = [t["id"] for p in phases for t in p["tasks"]]
    dup = {i for i in ids if ids.count(i) > 1}
    if dup:
        raise ValueError(f"duplicate task ids in tasks.md: {sorted(dup)}")
    return phases


def tracker(phases):
    """Totals over parsed phases: {total, done, open, open_tasks, phases: [...]}."""
    all_tasks = [t for p in phases for t in p["tasks"]]
    done = sum(t["done"] for t in all_tasks)
    return {
        "total": len(all_tasks),
        "done": done,
        "open": len(all_tasks) - done,
        "open_tasks": [t for t in all_tasks if not t["done"]],
        "phases": [dict(p, done=sum(t["done"] for t in p["tasks"]), total=len(p["tasks"]))
                   for p in phases],
    }
