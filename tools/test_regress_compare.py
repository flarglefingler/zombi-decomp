#!/usr/bin/env python3
"""Tests of tools/regress_compare.py: a failed check is a FAIL and a baseline that holds one is a BAD BASELINE.

    .venv/bin/python tools/test_regress_compare.py      (the compare needs numpy and Pillow: the regress venv)

Each test builds a throw-away base/ and new/ folder of text outputs and runs the compare on them.
"""
import contextlib
import io
import os
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import regress_compare as rc  # noqa: E402

TRACEBACK = (
    "Traceback (most recent call last):\n"
    '  File "tools/check_x.py", line 3, in <module>\n'
    "    assert False, 'boom'\n"
    "AssertionError: boom\n"
)


class Outputs:
    """A base/ and a new/ folder with the given text outputs; `compare` runs the compare and returns (code, output)."""

    def __init__(self, base, new):
        self.tmp = tempfile.TemporaryDirectory()
        root = pathlib.Path(self.tmp.name)
        self.base, self.new = root / "base", root / "new"
        for d, files in ((self.base, base), (self.new, new)):
            d.mkdir()
            for name, text in files.items():
                (d / f"{name}.txt").write_text(text)
        (root / "selected").write_text("\n".join(new) + "\n")
        self.selected = root / "selected"

    def compare(self):
        argv = ["regress_compare.py", str(self.base), str(self.new), "300", str(self.selected)]
        out = io.StringIO()
        old, sys.argv = sys.argv, argv
        try:
            with contextlib.redirect_stdout(out):
                code = rc.main()
        finally:
            sys.argv = old
        return code, out.getvalue()

    def close(self):
        self.tmp.cleanup()


class FailedCheck(unittest.TestCase):
    def test_traceback_and_assertion_lines_are_failures(self):
        self.assertEqual(rc.failed_check("ok\n" + TRACEBACK), "Traceback (most recent call last):")
        self.assertEqual(rc.failed_check("x\nAssertionError: rows\n"), "AssertionError: rows")
        # (the census check's output can end with its own lines after the error)
        self.assertIsNotNone(rc.failed_check("1 line\nAssertionError: text\n  more\n"))

    def test_ordinary_output_is_not(self):
        self.assertIsNone(rc.failed_check("ok: the assertion held\n  AssertionError is a word here\nTracebacks: 3\n"))
        self.assertIsNone(rc.failed_check(""))


class Compare(unittest.TestCase):
    def check(self, base, new):
        o = Outputs(base, new)
        try:
            return o.compare()
        finally:
            o.close()

    def test_identical_passing_outputs_pass(self):
        code, out = self.check({"a": "1\n2\n"}, {"a": "1\n2\n"})
        self.assertEqual(code, 0)
        self.assertIn("ok    a: identical", out)

    def test_a_failing_new_output_fails_even_when_identical_to_the_baseline(self):
        code, out = self.check({"a": TRACEBACK}, {"a": TRACEBACK})
        self.assertEqual(code, 1)
        self.assertIn("FAIL  a: the check failed", out)
        self.assertIn("BAD BASELINE  a", out)
        self.assertNotIn("identical", out)

    def test_a_failing_new_output_against_a_good_baseline_is_a_fail_not_a_diff(self):
        code, out = self.check({"a": "ok\n"}, {"a": TRACEBACK})
        self.assertEqual(code, 1)
        self.assertIn("FAIL  a: the check failed", out)
        self.assertNotIn("DIFF", out)
        self.assertNotIn("BAD BASELINE", out)

    def test_a_bad_baseline_fails_when_the_new_output_passes(self):
        code, out = self.check({"a": TRACEBACK}, {"a": "ok\n"})
        self.assertEqual(code, 1)
        self.assertIn("BAD BASELINE  a", out)
        self.assertNotIn("FAIL  a", out)

    def test_a_bad_baseline_is_flagged_in_a_subset_run_too(self):
        code, out = self.check({"a": TRACEBACK, "b": "1\n"}, {"b": "1\n"})
        self.assertEqual(code, 1)
        self.assertIn("BAD BASELINE  a", out)
        self.assertIn("ok    b: identical", out)

    def test_a_new_case_without_a_baseline_that_fails_is_a_fail(self):
        code, out = self.check({}, {"a": TRACEBACK})
        self.assertEqual(code, 1)
        self.assertIn("FAIL  a: the check failed", out)

    def test_scan_lists_the_files_that_hold_a_failed_check(self):
        o = Outputs({}, {"good": "fine\n", "bad": "x\n" + TRACEBACK})
        try:
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = rc.scan([o.new / "good.txt", o.new / "bad.txt", o.new / "missing.txt"])
            self.assertEqual(code, 1)
            self.assertEqual(out.getvalue(), "bad: Traceback (most recent call last):\n")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rc.scan([o.new / "good.txt"]), 0)
        finally:
            o.close()


if __name__ == "__main__":
    unittest.main(verbosity=1)
