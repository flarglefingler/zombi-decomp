#!/usr/bin/env python3
"""Keep `NAME.cpp:123` citations right after a change that moves lines (a formatter, the paragraphing passes).

The docs, the code comments, the tools and the sound-audit tables cite source lines (about 1,200 of them: the open-trace
tables, `docs/marker-sweep.md`, `docs/sound_audit/*.csv`). A pass that adds or rewraps lines makes them point a few lines
off. Run this before committing such a pass, with the pass applied to the working tree:

    tools/cleanup_line_refs.py                 count what would change (the working tree against HEAD)
    tools/cleanup_line_refs.py --apply         rewrite the citations
    tools/cleanup_line_refs.py --base REV      compare against another revision

For every changed source file the diff against REV (`git diff -U0`) gives a map from old line numbers to new ones; a
citation `path/file.cpp:123` (or a range `:123-130`) is rewritten when the path names exactly one source file of the tree
(a bare `modifier.cpp` that exists in six folders is left alone and counted) and the line exists in the old file. A
citation to a line a reformat rewrote lands on the first new line of the rewritten block; a citation to an unchanged
line lands on that line wherever it moved. Citations that were already wrong stay as wrong as they were.
"""
import argparse
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402

RX_REF = re.compile(r"((?:[\w.+-]+/)*[\w.+-]+\.(?:cpp|h|mm|hpp|inl)):(\d+)(?:-(\d+))?\b")
RX_HUNK = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")
SOURCE_EXTS = (".cpp", ".h", ".mm", ".hpp", ".inl")
TEXT_EXTS = (".md", ".csv", ".txt", ".py", ".sh", ".cpp", ".h", ".mm", ".hpp", ".inl", ".cmake", ".yaml")


def git(*args):
    # a file that is new in the working tree (a merge's target) has no old version: `show` fails and gives ""
    return subprocess.run(["git", *args], cwd=cc.ROOT, capture_output=True, text=True, check=args[0] != "show").stdout


def hunks_of(base, path):
    out = git("diff", "-U0", "--no-color", base, "--", path)
    hunks = []
    for line in out.split("\n"):
        m = RX_HUNK.match(line)
        if m:
            a = int(m.group(1))
            b = int(m.group(2)) if m.group(2) is not None else 1
            c = int(m.group(3))
            d = int(m.group(4)) if m.group(4) is not None else 1
            hunks.append((a, b, c, d))
    return hunks


def map_line(hunks, n):
    """The new number of old line n."""
    offset = 0
    for a, b, c, d in hunks:
        if b == 0:  # an insertion after old line a
            if n > a:
                offset += d
            else:
                break
        elif n >= a + b:
            offset += d - b
        elif n >= a:
            return c + min(n - a, d - 1) if d > 0 else c + 1
        else:
            break
    return n + offset


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--base", default="HEAD")
    args = ap.parse_args()

    tracked = [p for p in git("ls-files").split("\n") if p]
    sources = [p for p in tracked if p.startswith("engine/src/") and p.endswith(SOURCE_EXTS)]
    changed = set(p for p in git("diff", "--name-only", args.base).split("\n") if p.endswith(SOURCE_EXTS))
    by_suffix = {}
    for p in sources:
        parts = p.split("/")
        for i in range(len(parts)):
            by_suffix.setdefault("/".join(parts[i:]), []).append(p)
    maps = {}
    old_len = {}
    for p in changed:
        maps[p] = hunks_of(args.base, p)
        old_len[p] = len(git("show", "%s:%s" % (args.base, p)).split("\n")) if p in sources else 0

    stats = dict(refs=0, rewritten=0, unchanged=0, ambiguous=0, unknown=0, out_of_range=0, files=0)
    targets = [p for p in tracked if p.endswith(TEXT_EXTS) and not p.startswith(("engine/build/", "out/"))]
    for path in targets:
        full = os.path.join(cc.ROOT, path)
        try:
            with open(full, encoding="utf-8", errors="surrogateescape") as f:
                text = f.read()
        except OSError:
            continue
        if ".cpp:" not in text and ".h:" not in text and ".mm:" not in text and ".hpp:" not in text and ".inl:" not in text:
            continue

        def sub(m):
            stats["refs"] += 1
            cands = by_suffix.get(m.group(1), [])
            if not cands:
                stats["unknown"] += 1
                return m.group(0)
            if len(set(cands)) != 1:
                stats["ambiguous"] += 1
                return m.group(0)
            target = cands[0]
            if target not in maps or not maps[target]:
                stats["unchanged"] += 1
                return m.group(0)
            n = int(m.group(2))
            if n < 1 or n > old_len[target]:
                stats["out_of_range"] += 1
                return m.group(0)
            new = map_line(maps[target], n)
            tail = ""
            if m.group(3):
                n2 = int(m.group(3))
                tail = "-%d" % (map_line(maps[target], n2) if n2 <= old_len[target] else n2)
            out = "%s:%d%s" % (m.group(1), new, tail)
            if out == m.group(0):
                stats["unchanged"] += 1
            else:
                stats["rewritten"] += 1
            return out

        new_text = RX_REF.sub(sub, text)
        if new_text != text:
            stats["files"] += 1
            if args.apply:
                with open(full, "w", encoding="utf-8", errors="surrogateescape") as f:
                    f.write(new_text)
    print("line citations: %(refs)d found, %(rewritten)d %(verb)s in %(files)d files; %(unchanged)d need no change, "
          "%(ambiguous)d name a file that is not unique, %(unknown)d name no source file, %(out_of_range)d point past "
          "the old file's end" % dict(stats, verb="rewritten" if args.apply else "would be rewritten"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
