#!/usr/bin/env python3
"""How dense the code is: blank lines, long unbroken runs, lines that hold several statements.

The facelift's wave 1b measure (docs/after-finishing/cleanup-plan.md, section 12). Per top-level folder of
`engine/src` (abi, gear, lyn, rabbids, host) and in total:

  lines        all lines of the .h/.cpp/.mm/.hpp/.inl files
  blank        blank lines as a share of all lines
  runs >= N    runs of N or more consecutive non-blank lines (default N = 40), the ones that read as a wall of text
  multi        lines that hold two or more statements (`a = 1; b = 2;`, `case 1: x = 1; break;`, `T f() { a; return b; }`;
               a `for (;;)` header does not count: only a `;` outside parentheses does)
  one-line     an if/for/while with its one-statement body on the same line (`if (x) return;`)
               (both are the heuristic of tools/cleanup_measure.py, so the numbers compare with the audit's)
  over 120     lines longer than 120 characters

    tools/cleanup_density.py                 the table
    tools/cleanup_density.py --run-min 25    runs of 25 or more
    tools/cleanup_density.py --json out.json the numbers as JSON too
    tools/cleanup_density.py --list-runs     every long run as file:first-last, longest first (for the paragraphing)

Read-only; heuristic where it says so (the packed count), exact for the other columns.
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_measure as cm  # noqa: E402

SIDES = ("abi", "gear", "lyn", "rabbids", "host")
RX_ONE_LINE = re.compile(r"^\s*(if|for|while)\s*\(.*\)\s*(return|break|continue|[A-Za-z_][\w.>\[\]-]*\s*=)[^;]*;\s*$")


def statements_on(line):
    """How many statements one (comment- and string-masked) line holds: its `;` outside parentheses, a for header
    not counted."""
    count = 0
    depth = 0
    i = 0
    n = len(line)
    while i < n:
        c = line[i]
        if c == "(":
            depth += 1
        elif c == ")":
            depth = max(depth - 1, 0)
        elif c == ";" and depth == 0:
            count += 1
        i += 1
    return count


def source_files():
    for dirpath, _dirs, files in os.walk(cm.SRC):
        for name in sorted(files):
            if name.endswith(cm.EXTS):
                yield os.path.join(dirpath, name)


def runs_of(lines, run_min):
    """Yield (first, last), 1-based, for each run of run_min or more consecutive non-blank lines."""
    start = None
    for i, line in enumerate(lines + [""]):
        if line.strip():
            if start is None:
                start = i
        elif start is not None:
            if i - start >= run_min:
                yield start + 1, i
            start = None


def measure(run_min):
    sides = {s: dict(lines=0, blank=0, runs=0, multi=0, oneline=0, over120=0, files=0) for s in SIDES}
    long_runs = []
    for path in source_files():
        rel = os.path.relpath(path, cm.SRC)
        side = rel.split("/")[0]
        if side not in sides:
            continue
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        lines = text.split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        d = sides[side]
        d["files"] += 1
        d["lines"] += len(lines)
        d["blank"] += sum(1 for l in lines if not l.strip())
        d["over120"] += sum(1 for l in lines if len(l) > 120)
        code, _ = cm.strip(text)
        for l in code.split("\n"):
            if statements_on(l) >= 2:
                d["multi"] += 1
            elif RX_ONE_LINE.search(l):
                d["oneline"] += 1
        for a, b in runs_of(lines, run_min):
            d["runs"] += 1
            long_runs.append((b - a + 1, rel, a, b))
    total = {k: sum(sides[s][k] for s in SIDES) for k in ("files", "lines", "blank", "runs", "multi", "oneline", "over120")}
    return sides, total, sorted(long_runs, reverse=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--run-min", type=int, default=40)
    ap.add_argument("--src", help="measure this folder instead of engine/src (an older tree, unpacked)")
    ap.add_argument("--json")
    ap.add_argument("--list-runs", action="store_true")
    args = ap.parse_args()
    if args.src:
        cm.SRC = os.path.abspath(args.src)
    sides, total, long_runs = measure(args.run_min)
    if args.list_runs:
        for n, rel, a, b in long_runs:
            print("%4d  %s:%d-%d" % (n, rel, a, b))
        return 0
    print("| area | files | lines | blank | runs >= %d | multi-statement | one-line if/for | over 120 |" % args.run_min)
    print("|---|---|---|---|---|---|---|---|")
    for name, d in list(sides.items()) + [("TOTAL", total)]:
        print("| %s | %d | %d | %.1f%% | %d | %d | %d | %d |" % (name, d["files"], d["lines"], 100.0 * d["blank"] / max(d["lines"], 1),
                                                           d["runs"], d["multi"], d["oneline"], d["over120"]))
    if args.json:
        with open(args.json, "w") as f:
            json.dump({"sides": sides, "total": total, "run_min": args.run_min}, f, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
