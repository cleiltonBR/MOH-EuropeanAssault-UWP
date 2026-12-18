#!/usr/bin/env python3
"""Synthetic tests for replay_gen_hand_edits.py (fake gen/ under /tmp).

Run:  python3 tools/test_replay_gen_hand_edits.py
Proves: insertion at the recorded line, idempotence (second run and
--check change nothing), identical code in two functions is applied to
both (marker/exact-line checks are function-scoped), loud atomic failure
listing every unappliable edit while writing nothing, manual-review
refusal, and relative-offset replay via --reference-gen when the function
has moved.
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent / "replay_gen_hand_edits.py"

FAKE_GEN = """\
/* fake generated chunk */
#include "recomp_types.h"
void sub_00001000(void)
{
    eax = 1;
    return;
}
void sub_00002000(void)
{
    eax = 2;
    return;
}
"""

PROBE = "    { extern void probe(void); probe(); } /* PROBE */"
EDITS = f"""\
Hand edits preamble prose, ignored before the first header.

recomp_0001.c:3  in None
    extern void probe(void); /* PROBE */
recomp_0001.c:5  in sub_00001000
{PROBE}
recomp_0001.c:10  in sub_00002000
{PROBE}
"""


class ReplayTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory(prefix="replay-gen-test-")
        root = Path(self.tmp.name)  # under /tmp
        self.gen = root / "gen"
        self.gen.mkdir()
        (self.gen / "recomp_0001.c").write_text(FAKE_GEN, encoding="utf-8")
        self.edits = root / "gen_hand_edits.txt"
        self.edits.write_text(EDITS, encoding="utf-8")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def run_tool(self, *extra: str, edits: Path | None = None,
                 gen: Path | None = None) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(TOOL), str(gen or self.gen),
             "--edits", str(edits or self.edits), *extra],
            capture_output=True, text=True)

    def gen_text(self) -> str:
        return (self.gen / "recomp_0001.c").read_text(encoding="utf-8")

    def test_apply_then_idempotent(self) -> None:
        check = self.run_tool("--check")
        self.assertEqual(check.returncode, 1, check.stdout + check.stderr)
        self.assertEqual(self.gen_text(), FAKE_GEN)  # --check wrote nothing

        first = self.run_tool()
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        text = self.gen_text()
        # Identical code applied inside BOTH functions, not skipped after
        # the first because the marker/line already exists in the file.
        self.assertEqual(text.count(PROBE.strip()), 2)
        self.assertEqual(text.count("extern void probe(void); /* PROBE */"), 1)
        lines = text.splitlines()
        self.assertIn("probe();", lines[5])   # inside sub_00001000
        self.assertIn("probe();", lines[11])  # inside sub_00002000

        second = self.run_tool()
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertIn("already present", second.stdout)
        self.assertEqual(self.gen_text(), text)  # idempotent: no change

        check = self.run_tool("--check")
        self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
        self.assertEqual(self.gen_text(), text)

    def test_loud_atomic_failure_lists_everything(self) -> None:
        bad = Path(self.tmp.name) / "bad_edits.txt"
        bad.write_text(
            "recomp_0001.c:5  in sub_00001000\n"
            f"{PROBE}\n"
            "recomp_0001.c:5  in sub_00009999\n"
            "    { extern void x(void); x(); } /* MISSING-FUNCTION */\n"
            "recomp_9999.c:5  in sub_00001000\n"
            "    { extern void y(void); y(); } /* MISSING-FILE */\n"
            "recomp_0001.c:2  in sub_00002000\n"
            "    { extern void z(void); z(); } /* LINE-OUTSIDE-FUNCTION */\n",
            encoding="utf-8")
        result = self.run_tool(edits=bad)
        self.assertEqual(result.returncode, 1)
        output = result.stdout + result.stderr
        for marker in ("MISSING-FUNCTION", "MISSING-FILE",
                       "LINE-OUTSIDE-FUNCTION"):
            self.assertIn(marker, output)  # every failure listed, not just one
        self.assertIn("NOTHING WRITTEN", output)
        # Atomic: even the valid first edit was not written.
        self.assertEqual(self.gen_text(), FAKE_GEN)

    def test_manual_review_edit_refused_then_forced(self) -> None:
        edits = Path(self.tmp.name) / "manual_edits.txt"
        edits.write_text(
            "recomp_0001.c:5  in sub_00001000\n"
            "    PUSH32(esp, 1024); /* CAP: was 0x96 */\n",
            encoding="utf-8")
        refused = self.run_tool(edits=edits)
        self.assertEqual(refused.returncode, 1)
        self.assertIn("MANUAL", refused.stdout)
        self.assertEqual(self.gen_text(), FAKE_GEN)

        forced = self.run_tool("--force-manual", edits=edits)
        self.assertEqual(forced.returncode, 0, forced.stdout + forced.stderr)
        self.assertIn("PUSH32(esp, 1024);", self.gen_text())

    def test_relative_offset_with_reference_gen(self) -> None:
        # Reference (edited) tree: function starts at line 3, edit at line 5.
        reference = Path(self.tmp.name) / "reference-gen"
        reference.mkdir()
        (reference / "recomp_0001.c").write_text(FAKE_GEN, encoding="utf-8")
        edits = Path(self.tmp.name) / "relative_edits.txt"
        edits.write_text(
            "recomp_0001.c:5  in sub_00001000\n" + PROBE + "\n",
            encoding="utf-8")
        # Fresh tree: the same function moved down by 10 padding lines, so
        # the recorded absolute line 5 is no longer inside it.
        padding = "".join(f"/* padding {i} */\n" for i in range(10))
        (self.gen / "recomp_0001.c").write_text(
            padding + FAKE_GEN, encoding="utf-8")

        no_reference = self.run_tool(edits=edits)
        self.assertEqual(no_reference.returncode, 1)  # refuses to guess
        self.assertIn("--reference-gen", no_reference.stdout)

        with_reference = self.run_tool(
            "--reference-gen", str(reference), edits=edits)
        self.assertEqual(with_reference.returncode, 0,
                         with_reference.stdout + with_reference.stderr)
        lines = self.gen_text().splitlines()
        # Function definition now at line 13 (index 12); relative offset
        # +2 puts the probe at line 15 (index 14), before `eax = 1;`.
        self.assertIn("sub_00001000", lines[12])
        self.assertIn("probe();", lines[14])
        self.assertIn("eax = 1;", lines[15])


if __name__ == "__main__":
    unittest.main(verbosity=2)
