#!/usr/bin/env python3
"""Checks that a readability pass loses no address citation, [V]/[I] marker or cross-reference.

A facelift renames, moves, merges and reflows code; the evidence in its comments must survive. This extracts, per
source file, every token that carries evidence and compares the project-wide multiset before and after:

  address     0x followed by 5 to 8 hex digits, anywhere in the file (comments and code), upper-cased
  marker      [V] and [I]
  docref      a docs/ path or a *.md name in a comment, with a section after it when there is one ("player.md, Crouch")
  bugref      known-bugs / deviations / open-traces numbers in comments: "#58", "T24", "OT-1219", "bug 259"
  offset      +0xNN field offsets in comments
  ghidra      FUN_/DAT_ names in comments (the old way of citing a function)

    tools/check_comment_preservation.py snapshot before.json      write the snapshot of engine/src (and docs with --docs)
    tools/check_comment_preservation.py compare before.json       compare the tree now with that snapshot
    tools/check_comment_preservation.py compare before.json after.json    compare two snapshots
    tools/check_comment_preservation.py census                    print the counts per kind and per top folder

compare exits 1 when a token occurs fewer times than before (a lost citation), printing it with the files that held
it. A token that merges legitimately (two comments saying the same thing became one) goes in an allow file (--allow,
one "KIND TOKEN COUNT" per line = how many may be missing); it never silently passes. New tokens are reported, not an
error. Files are not matched by path (a facelift moves them): the totals are what must not drop, the per-file lists
only say where to look.
"""
import argparse
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_measure as cm  # noqa: E402

ROOT = cm.ROOT

RE_ADDR = re.compile(r"\b0x([0-9A-Fa-f]{5,8})\b")
RE_MARK = re.compile(r"\[(V|I)\]")
RE_DOC = re.compile(r"((?:docs/)?[A-Za-z0-9_./-]+\.md)(?:[ ,:]+(?:§\s*)?(?:section\s+)?([A-Z#]?[0-9][0-9.]*|[A-Z][A-Za-z ]{2,24}?)(?=[,;.)\n]|$))?")
RE_BUG = re.compile(r"(?:\bOT-\d+|\bknown[- ]bugs?\.?(?:md)?\s*#?\d+|\bbug\s*#?\d+|\bdeviations?\.?(?:md)?\s*[A-Z]?\d+|\b[TD]\d{1,3}\b|(?<![\w&])#\d{1,4}\b)")
RE_OFF = re.compile(r"\+0x[0-9A-Fa-f]{1,5}\b")
RE_GHIDRA = re.compile(r"\b(?:FUN|DAT|PTR|LAB)_[0-9A-Fa-f]{6,8}\b")
KINDS = ("address", "marker", "docref", "bugref", "offset", "ghidra")


def extract(text):
    """Return {kind: Counter(token)} for one file's text."""
    code, comment_lines = cm.strip(text)
    raw = text.split("\n")
    comments = "\n".join(raw[i] for i in sorted(comment_lines) if i < len(raw))
    out = {k: collections.Counter() for k in KINDS}
    for m in RE_ADDR.finditer(text):
        out["address"]["0x" + m.group(1).upper().zfill(8)] += 1
    for m in RE_MARK.finditer(comments):
        out["marker"]["[%s]" % m.group(1)] += 1
    for m in RE_DOC.finditer(comments):
        path = m.group(1).split("/")[-1]
        sec = (m.group(2) or "").strip()
        out["docref"][path + ((" " + sec) if sec and re.match(r"[A-Z#]?\d", sec) else "")] += 1
    for m in RE_BUG.finditer(comments):
        out["bugref"][re.sub(r"\s+", " ", m.group(0).lower())] += 1
    for m in RE_OFF.finditer(comments):
        out["offset"][m.group(0).upper().replace("0X", "0x")] += 1
    for m in RE_GHIDRA.finditer(comments):
        out["ghidra"][m.group(0)] += 1
    return out


def scan(with_docs):
    files = {}
    for p, rel in cm.collect():
        with open(p, encoding="utf-8", errors="replace") as f:
            files["engine/src/" + rel] = extract(f.read())
    if with_docs:
        for dp, dn, fn in os.walk(os.path.join(ROOT, "docs")):
            for f in fn:
                if f.endswith(".md"):
                    p = os.path.join(dp, f)
                    with open(p, encoding="utf-8", errors="replace") as fh:
                        t = fh.read()
                    d = {k: collections.Counter() for k in KINDS}
                    for m in RE_ADDR.finditer(t):
                        d["address"]["0x" + m.group(1).upper().zfill(8)] += 1
                    d["marker"]["[V]"] = t.count("[V]")
                    d["marker"]["[I]"] = t.count("[I]")
                    files[os.path.relpath(p, ROOT)] = d
    return files


def totals(files):
    tot = {k: collections.Counter() for k in KINDS}
    where = {k: collections.defaultdict(list) for k in KINDS}
    for path, d in files.items():
        for k in KINDS:
            for tok, n in d[k].items():
                if n:
                    tot[k][tok] += n
                    where[k][tok].append(path)
    return tot, where


def to_json(files):
    return {p: {k: dict(c) for k, c in d.items() if c} for p, d in files.items()}


def from_json(obj):
    files = {}
    for p, d in obj.items():
        files[p] = {k: collections.Counter(d.get(k, {})) for k in KINDS}
    return files


def load(path):
    with open(path) as f:
        return from_json(json.load(f))


def load_allow(path):
    allow = {}
    if path:
        for line in open(path):
            line = line.split("#")[0].strip()
            if line:
                kind, tok, n = line.rsplit(None, 2) if line.count(" ") >= 2 else (line.split()[0], line.split()[1], "1")
                allow[(kind, tok)] = int(n)
    return allow


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=["snapshot", "compare", "census"])
    ap.add_argument("files", nargs="*")
    ap.add_argument("--docs", action="store_true", help="also count the addresses and markers in docs/*.md")
    ap.add_argument("--allow", help="file of accepted losses: KIND TOKEN COUNT per line")
    args = ap.parse_args()

    if args.mode == "snapshot":
        if not args.files:
            ap.error("snapshot needs an output file")
        files = scan(args.docs)
        with open(args.files[0], "w") as f:
            json.dump(to_json(files), f)
        tot, _ = totals(files)
        print("snapshot of %d files -> %s: %s" % (len(files), args.files[0],
              ", ".join("%s %d (%d distinct)" % (k, sum(tot[k].values()), len(tot[k])) for k in KINDS)))
        return 0

    if args.mode == "census":
        files = scan(args.docs)
        tot, _ = totals(files)
        print("| kind | total | distinct |\n|---|---|---|")
        for k in KINDS:
            print("| %s | %d | %d |" % (k, sum(tot[k].values()), len(tot[k])))
        per = collections.defaultdict(lambda: collections.Counter())
        for p, d in files.items():
            top = "/".join(p.split("/")[:4]) if p.startswith("engine/src/gamecode") else "/".join(p.split("/")[:3])
            for k in KINDS:
                per[top][k] += sum(d[k].values())
        print("\n| folder | " + " | ".join(KINDS) + " |\n|---|" + "---|" * len(KINDS))
        for top in sorted(per):
            print("| %s | %s |" % (top, " | ".join(str(per[top][k]) for k in KINDS)))
        return 0

    # compare
    if not args.files:
        ap.error("compare needs a before snapshot")
    before = load(args.files[0])
    after = load(args.files[1]) if len(args.files) > 1 else scan(args.docs)
    tb, wb = totals(before)
    ta, wa = totals(after)
    allow = load_allow(args.allow)
    lost = []
    gained = collections.Counter()
    for k in KINDS:
        for tok, n in tb[k].items():
            d = n - ta[k].get(tok, 0)
            if d > 0:
                ok = allow.get((k, tok), 0)
                if d > ok:
                    lost.append((k, tok, d - ok, n, wb[k][tok][:3]))
        for tok, n in ta[k].items():
            if n > tb[k].get(tok, 0):
                gained[k] += n - tb[k].get(tok, 0)
    print("before: %s" % ", ".join("%s %d" % (k, sum(tb[k].values())) for k in KINDS))
    print("after:  %s" % ", ".join("%s %d" % (k, sum(ta[k].values())) for k in KINDS))
    print("new tokens or extra uses: %s" % (", ".join("%s +%d" % kv for kv in gained.items()) or "none"))
    if lost:
        print("\nLOST (%d tokens occur fewer times than before):" % len(lost))
        for k, tok, d, n, files in sorted(lost)[:200]:
            print("  %-8s %-24s -%d of %d   was in %s" % (k, tok, d, n, ", ".join(files)))
        if len(lost) > 200:
            print("  ... %d more" % (len(lost) - 200))
        return 1
    print("\nOK: nothing lost.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
