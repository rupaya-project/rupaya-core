import random
import re
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from rupsite import facts  # noqa: E402
from rupsite.facts import (FINAL_BONUS, MINT_BLOCKS, SUBSIDY, TOTAL_SUPPLY, fmt_rupx, issued,  # noqa: E402
                           parse_tasks, subsidy, tracker)

REPO = HERE.parent.parent
TASKS = REPO / "specs/001-rupx-protocol-v1/tasks.md"


class Supply(unittest.TestCase):
    """SPEC.md §5.1, worked by hand: 525,600 x 19,025,875,190 = 9,999,999,999,864,000; + 136,000 = 10^16."""

    def test_hand_worked_total(self):
        self.assertEqual(525_600 * 19_025_875_190, 9_999_999_999_864_000)
        self.assertEqual(issued(MINT_BLOCKS), 10**16)
        self.assertEqual(fmt_rupx(issued(MINT_BLOCKS)), "100,000,000.00000000")
        self.assertEqual(fmt_rupx(SUBSIDY), "190.25875190")
        self.assertEqual(fmt_rupx(FINAL_BONUS), "0.00136000")

    def test_genesis_pays_nothing(self):
        self.assertEqual(subsidy(0), 0)
        self.assertEqual(issued(0), 0)

    def test_postcondition_issued_is_running_sum(self):
        heights = [1, 2, 3, MINT_BLOCKS - 1, MINT_BLOCKS, MINT_BLOCKS + 1, MINT_BLOCKS + 2, 10**9]
        heights += random.Random(7).sample(range(1, 2 * MINT_BLOCKS), 2000)
        for h in heights:
            self.assertEqual(issued(h), issued(h - 1) + subsidy(h), h)

    def test_invariant_never_above_total_and_flat_after(self):
        for h in [0, 1, MINT_BLOCKS // 2, MINT_BLOCKS - 1, MINT_BLOCKS, MINT_BLOCKS + 1, 10**12]:
            self.assertLessEqual(issued(h), TOTAL_SUPPLY)
        for h in [MINT_BLOCKS, MINT_BLOCKS + 1, 10**6, 10**12]:
            self.assertEqual(issued(h), TOTAL_SUPPLY)
            self.assertEqual(subsidy(h + 1), 0)

    def test_full_sum_exhaustive(self):
        self.assertEqual(sum(subsidy(h) for h in range(MINT_BLOCKS + 10)), TOTAL_SUPPLY)

    def test_flat_reward(self):
        self.assertEqual({subsidy(h) for h in range(1, MINT_BLOCKS)}, {SUBSIDY})
        self.assertEqual(subsidy(MINT_BLOCKS), SUBSIDY + FINAL_BONUS)

    def test_preconditions_refuse_bad_heights(self):
        for bad in (-1, -525_600, 1.5, 0.0, "1", None, True, False):
            with self.assertRaises(ValueError, msg=repr(bad)):
                subsidy(bad)
            with self.assertRaises(ValueError, msg=repr(bad)):
                issued(bad)

    def test_fmt_has_no_float_error(self):
        self.assertEqual(fmt_rupx(1), "0.00000001")
        self.assertEqual(fmt_rupx(issued(262_800)), "49,999,999.99932000")
        self.assertEqual(fmt_rupx(TOTAL_SUPPLY, 0), "100,000,000")


class Tasks(unittest.TestCase):
    def test_sample_exact(self):
        phases = parse_tasks((HERE / "fixtures/tasks_sample.md").read_text())
        self.assertEqual([p["id"] for p in phases], ["Phase 1", "Phase 2"])
        ids = [(t["id"], t["done"]) for p in phases for t in p["tasks"]]
        self.assertEqual(ids, [("T001", True), ("T002", True), ("T003", False), ("T004", False), ("T005", True)])
        t3 = phases[0]["tasks"][2]
        self.assertEqual(t3["text"], "Still open")
        self.assertEqual(t3["notes"], ["Ready: guide written. Waiting on: volunteers."])
        self.assertEqual(phases[1]["tasks"][0]["notes"], ["Done: this note belongs to T004"])
        self.assertEqual(phases[1]["title"], "User Story 1 - Send money (Priority: P1)")
        t = tracker(phases)
        self.assertEqual((t["total"], t["done"], t["open"]), (5, 3, 2))
        self.assertEqual(t["done"] + t["open"], t["total"])

    def test_real_tasks_match_hand_count(self):
        text = TASKS.read_text()
        done = len(re.findall(r"(?m)^- \[[xX]\] T\d{3}", text))
        open_ = len(re.findall(r"(?m)^- \[ \] T\d{3}", text))
        t = tracker(parse_tasks(text))
        self.assertEqual((t["done"], t["open"], t["total"]), (done, open_, done + open_))
        self.assertGreater(t["total"], 100)

    def test_rejects_duplicates_and_orphans(self):
        with self.assertRaises(ValueError):
            parse_tasks("## Phase 1: A\n- [ ] T001 a\n- [x] T001 b\n")
        with self.assertRaises(ValueError):
            parse_tasks("- [ ] T001 before any phase\n")

    def test_each_line_adds_exactly_one_task(self):
        base = "## Phase 1: A\n"
        for n in range(0, 30):
            text = base + "".join(f"- [{' ' if i % 3 else 'x'}] T{i:03d} task\n" for i in range(n))
            t = tracker(parse_tasks(text))
            self.assertEqual(t["total"], n)
            self.assertEqual(t["done"], len([i for i in range(n) if i % 3 == 0]))


if __name__ == "__main__":
    unittest.main()


class SpecAgrees(unittest.TestCase):
    """facts.py copies its constants from SPEC.md; fail the build if SPEC.md changes under it."""

    def test_issuance_and_block_time_match_spec(self):
        spec = (REPO / "SPEC.md").read_text(encoding="utf-8")
        sec = spec[spec.index("### §5.1 Issuance"):]
        sec = sec[:sec.index("\n## ")]  # to the end of §5
        m = re.search(r"`1 ≤ h ≤ ([\d,]+)`: ([\d,]+), plus ([\d,]+) more at `h = ([\d,]+)`", sec)
        self.assertIsNotNone(m, "SPEC §5.1 issuance line changed shape")
        mint, sub, bonus, at = (int(x.replace(",", "")) for x in m.groups())
        self.assertEqual((mint, sub, bonus, at), (MINT_BLOCKS, SUBSIDY, FINAL_BONUS, MINT_BLOCKS))
        self.assertIn(f"`T = {facts.BLOCK_SECONDS}`", sec)


class MalformedTasks(unittest.TestCase):
    def test_a_near_miss_task_line_is_refused(self):
        for bad in ("  - [ ] T126 indented", "- [] T131 no space", "* [ ] T132 star bullet"):
            with self.assertRaises(ValueError, msg=bad):
                facts.parse_tasks("## Phase 1: Setup\n- [x] T001 ok\n" + bad + "\n")
