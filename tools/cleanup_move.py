#!/usr/bin/env python3
"""Move files and folders with their references: `git mv`, `#include` lines, CMake lists, scripts and docs.

The move half of the facelift (docs/after-finishing/cleanup-plan.md, 7 and wave 1; docs/after-finishing/facelift-tools.md).
Symbols are renamed by tools/cleanup_rename.py; this moves the places they live in.

    tools/cleanup_move.py --dry-run                       every approved file/folder row of docs/names.csv
    tools/cleanup_move.py --apply [--mark-applied]
    tools/cleanup_move.py --dry-run --move SRC DST [--move SRC DST ...]      an ad hoc move (repo-relative paths)
    tools/cleanup_move.py ... --docs rewrite --comments rewrite              also fix paths in docs / source comments

What it does, in this order:
  1. The plan: every tracked file under a moved folder moves with it; a file row names the file's final path (so it
     wins over a folder row above it). Refused: a destination that exists, a case-only rename (macOS and Windows file
     systems are case-insensitive: the plan never renames `mth` to `MTH`), two sources for one destination.
  2. `#include "x"` lines. An include is resolved the way the compiler does (the includer's folder, then the include
     roots of CMakeLists.txt: `engine/src`, each `engine/src/engine/<system>`, `engine/src/host`, `engine/src/gamecode`
     and the gamecode's aliases `abi/ core/ reflx/ rabbids/`); when its target or its includer moves, the line is
     rewritten in the style it had (same root when that still holds, else the first root the new path is under, a
     relative include stays relative). A root that is itself a moved folder moves with it. `--roots-file` replaces the
     root table (JSON, [[prefix, dir], ...]).
  3. Path mentions in the text files that name paths: CMake (`src/engine/data/big/lzo.cpp`), `tools/*.py`, `*.sh` (the
     regress boundary check), `*.md`, data tables. A path is found in its repo-relative form, without `engine/`,
     without `engine/src/`, and in every include-root form (`rabbids/music/music_player.h`), whole-path (a name that
     continues is not a match). Docs and source comments are only rewritten with `--docs rewrite` / `--comments
     rewrite`; with `report` they are listed. docs/names.csv is never touched (it records the old paths).
  4. What it cannot see, listed for the hand: a folder named as a bare word in a CMake list (`foreach(dir abi core ...)`),
     a mention of a parent folder of a moved folder (`engine/src/gamecode/**/*` in regress.sh), a path assembled from
     pieces in a script, a bare file name in prose (listed with `--basenames`; rewritten when `--docs rewrite` and the
     name is unique and distinctive), a file name in a string of the program.
  5. `--apply`: the edits are written, then `git mv` moves each file (empty folders go with `git mv`). `git diff -M
     --stat` afterwards shows renames plus the include and CMake lines: nothing else.
"""
import argparse
import collections
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402
import cleanup_names as nm  # noqa: E402

INCLUDE_RX = re.compile(r'^(\s*#\s*include\s*")([^"\n]+)(")', re.M)
TEXT_EXTS = (".md", ".py", ".sh", ".txt", ".csv", ".cmake", ".json", ".metal", ".yml", ".yaml", ".toml", ".plist", ".in")
SKIP_PATH_REWRITE = ("docs/names.csv",)  # it records the old paths
SKIP_PATH_PREFIXES = ("tools/cleanup_", "tools/test_cleanup", "tools/check_doc_paths", "tools/check_comment_preservation")  # their examples


def default_roots():
    """The include roots as (prefix, directory) pairs (engine/CMakeLists.txt)."""
    roots = [("", "engine/src")]
    eng = os.path.join(cc.ROOT, "engine", "src", "engine")
    if os.path.isdir(eng):
        roots += [("", "engine/src/engine/" + d) for d in sorted(os.listdir(eng)) if os.path.isdir(os.path.join(eng, d))]
    roots += [("", "engine/src/host"), ("", "engine/src/gamecode")]
    roots += [("abi/", "engine/src/abi"), ("core/", "engine/src/core"), ("reflx/", "engine/src/gamecode/reflx"),
              ("rabbids/", "engine/src/gamecode/rabbids")]
    return roots


class Plan:
    def __init__(self, moves, roots, files):
        self.files = set(files)
        self.moves = {}  # old path -> new path (files)
        self.folder_moves = {}
        for src, dst in moves:
            if src in self.files:
                self.moves[src] = dst
            else:
                self.folder_moves[src.rstrip("/")] = dst.rstrip("/")
        for src, dst in sorted(self.folder_moves.items()):
            for f in sorted(self.files):
                if f.startswith(src + "/") and f not in self.moves:
                    self.moves[f] = dst + f[len(src):]
        # a file row named the final path of a file under a moved folder: it was set above only when not named
        self.roots_old = roots
        self.roots_new = [(p, self.mapped_dir(d)) for p, d in roots]

    def mapped(self, path):
        return self.moves.get(path, path)

    def mapped_dir(self, d):
        best = None
        for src in self.folder_moves:
            if d == src or d.startswith(src + "/"):
                if best is None or len(src) > len(best):
                    best = src
        return self.folder_moves[best] + d[len(best):] if best else d

    def check(self):
        errors = []
        dest = {}
        for s, d in self.moves.items():
            if s == d:
                continue
            if d in self.files and d not in self.moves:
                errors.append("%s: the destination %s exists" % (s, d))
            if d.lower() in dest:
                errors.append("%s and %s both move to %s (case-insensitively)" % (s, dest[d.lower()], d))
            dest[d.lower()] = s
            if s.lower() == d.lower() and s != d:
                errors.append("%s -> %s is a case-only rename" % (s, d))
        for s, d in self.folder_moves.items():
            if s.lower() == d.lower() and s != d:
                errors.append("folder %s -> %s is a case-only rename" % (s, d))
        return errors


def resolve_include(includer, text, roots, files):
    """(target path, (prefix, dir) or None for an includer-relative include) or (None, None)."""
    cand = os.path.normpath(os.path.join(os.path.dirname(includer), text)).replace("\\", "/")
    if cand in files:
        return cand, None
    for prefix, d in roots:
        if text.startswith(prefix):
            c = d + "/" + text[len(prefix):]
            if c in files:
                return c, (prefix, d)
    return None, None


def new_include(includer_new, target_new, how, roots_new, roots_old):
    """The include string for `target_new` written in the style `how` (None: relative to the includer)."""
    if how is None:
        rel = os.path.relpath(target_new, os.path.dirname(includer_new)).replace("\\", "/")
        if not rel.startswith(".."):
            return rel
    prefix, d = how if how else (None, None)
    if how:
        # the same root, moved along with its folder when it is one
        d_new = roots_new[roots_old.index(how)][1]
        if target_new.startswith(d_new + "/"):
            return prefix + target_new[len(d_new) + 1:]
    for p, dd in roots_new:
        if target_new.startswith(dd + "/") and dd != "engine/src/host":
            return p + target_new[len(dd) + 1:]
    for p, dd in roots_new:
        if target_new.startswith(dd + "/"):
            return p + target_new[len(dd) + 1:]
    return None


def spellings(old, new, roots_old, roots_new):
    """(old spelling, new spelling) pairs of a path as a text may write it: repo-relative, without `engine/`, without
    `engine/src/`, and relative to each include root."""
    out = [(old, new)]
    for strip in ("engine/", "engine/src/"):
        if old.startswith(strip):
            out.append((old[len(strip):], new[len(strip):] if new.startswith(strip) else new))
    for (prefix, od), (_, nd) in zip(roots_old, roots_new):
        if old.startswith(od + "/"):
            out.append((prefix + old[len(od) + 1:], (prefix + new[len(nd) + 1:]) if new.startswith(nd + "/") else new))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--dry-run", action="store_true")
    g.add_argument("--apply", action="store_true")
    ap.add_argument("--map", default=nm.NAMES_CSV)
    ap.add_argument("--move", nargs=2, action="append", metavar=("SRC", "DST"), default=[])
    ap.add_argument("--path", action="append", default=[], help="only map rows whose old_file is under this prefix")
    ap.add_argument("--roots-file")
    ap.add_argument("--docs", choices=["report", "rewrite"], default="report")
    ap.add_argument("--comments", choices=["report", "rewrite"], default="report")
    ap.add_argument("--basenames", action="store_true", help="also list bare file names in docs (rewritten with --docs rewrite)")
    ap.add_argument("--mark-applied", action="store_true")
    ap.add_argument("--list", type=int, default=6, help="files listed per category")
    a = ap.parse_args(argv)

    files = cc.git_files()
    fileset = set(files)
    rows = nm.load_map(a.map)
    moves = [tuple(m) for m in a.move]
    used_rows = []
    if not moves:
        for r in rows:
            if r["kind"] in ("file", "folder") and r["status"] == "approved" and r["new_file"] and r["new_file"] != r["old_file"] \
                    and (not a.path or any(nm.under(r["old_file"], p) for p in a.path)):
                moves.append((r["old_file"].rstrip("/"), r["new_file"].rstrip("/")))
                used_rows.append(r)
        errors, _ = nm.validate(rows, verbose=False)
        if errors:
            for e in errors[:20]:
                print("ERROR  " + e)
            sys.exit("the map has errors: fix them (cleanup_names.py validate)")
    # file rows win over folder rows: expand folders first, then let file rows override
    folder_moves = [(s, d) for s, d in moves if s not in fileset]
    file_moves = [(s, d) for s, d in moves if s in fileset]
    roots = default_roots()
    if a.roots_file:
        roots = [tuple(x) for x in json.load(open(a.roots_file))]
    plan = Plan(folder_moves, roots, files)
    for s, d in file_moves:
        plan.moves[s] = d
    plan.roots_new = [(p, plan.mapped_dir(d)) for p, d in roots]
    errors = plan.check()
    changed = {s: d for s, d in plan.moves.items() if s != d}
    print("%d files move (%d folder rows, %d file rows)" % (len(changed), len(folder_moves), len(file_moves)))
    if errors:
        for e in errors:
            print("ERROR  " + e)
        return 1
    if not changed:
        return 0

    # 2. includes
    edits = collections.defaultdict(list)  # path (old) -> [(start, end, new text)]
    include_count = collections.Counter()
    unresolved = collections.Counter()
    for f in files:
        if not f.endswith(cc.SOURCE_EXTS):
            continue
        text = cc.read(f)
        f_new = plan.mapped(f)
        for m in INCLUDE_RX.finditer(text):
            target, how = resolve_include(f, m.group(2), roots, fileset)
            if target is None:
                unresolved[f] += 1
                continue
            t_new = plan.mapped(target)
            if t_new == target and f_new == f:
                continue
            ni = new_include(f_new, t_new, how, plan.roots_new, roots)
            if ni is None:
                print("WARN   %s: no include root reaches %s (was \"%s\")" % (f, t_new, m.group(2)))
                continue
            if ni != m.group(2):
                edits[f].append((m.start(2), m.end(2), ni))
                include_count[f] += 1
    print("#include lines rewritten: %d in %d files" % (sum(include_count.values()), len(include_count)))

    # 3. path mentions
    variants = {}
    for s, d in list(changed.items()) + list(plan.folder_moves.items()):
        for old_sp, new_sp in spellings(s, d, roots, plan.roots_new):
            if old_sp != new_sp:
                variants.setdefault(old_sp, new_sp)
    rx = re.compile(r"(?<![A-Za-z0-9_./~-])(%s)(?![A-Za-z0-9_-])(?!\.[A-Za-z0-9_])" % "|".join(
        re.escape(k) for k in sorted(variants, key=len, reverse=True)))
    # a file path continues with its extension, a folder path with "/": the lookahead above forbids ".x" after a match,
    # which a file's own extension is already part of
    mention_counts = collections.defaultdict(collections.Counter)
    for f in files:
        is_src = f.endswith(cc.SOURCE_EXTS)
        is_text = f.endswith(TEXT_EXTS) or os.path.basename(f) == "CMakeLists.txt"
        if f in SKIP_PATH_REWRITE or f.startswith(SKIP_PATH_PREFIXES) or not (is_src or is_text):
            continue
        text = cc.read(f)
        cat = "docs" if f.endswith(".md") else ("comments" if is_src else "scripts")
        mode = a.docs if cat == "docs" else (a.comments if cat == "comments" else "rewrite")
        for m in rx.finditer(text):
            if is_src and re.match(r"\s*#\s*include", text[text.rfind("\n", 0, m.start()) + 1:]):
                continue  # an include line: handled above
            mention_counts[cat][f] += 1
            if mode == "rewrite":
                edits[f].append((m.start(1), m.end(1), variants[m.group(1)]))
    for cat in ("scripts", "docs", "comments"):
        c = mention_counts.get(cat, {})
        verb = "rewritten" if (cat == "scripts" or (cat == "docs" and a.docs == "rewrite") or (cat == "comments" and a.comments == "rewrite")) else "only listed (--%s rewrite)" % cat
        print("path mentions in %s: %d in %d files, %s" % (cat, sum(c.values()), len(c), verb))
        for f, n in sorted(c.items(), key=lambda x: -x[1])[:a.list]:
            print("      %4d  %s" % (n, f))

    # 4. what it cannot see
    for s in plan.folder_moves:
        bare = os.path.basename(s)
        parent = os.path.dirname(s)
        for f in files:
            if f.endswith("CMakeLists.txt") or f.endswith(".cmake") or f.endswith(".sh"):
                t = cc.read(f)
                for ln, line in enumerate(t.split("\n"), 1):
                    if re.search(r"(?<![A-Za-z0-9_./-])" + re.escape(parent) + r"(?![A-Za-z0-9_-])", line) and not rx.search(line):
                        print("HAND   %s:%d mentions the parent folder %s of a moved folder: %s" % (f, ln, parent, line.strip()[:110]))
                    elif re.search(r"\bforeach\b.*(?<![\w/])%s(?![\w/])" % re.escape(bare), line):
                        print("HAND   %s:%d lists %s as a bare word: %s" % (f, ln, bare, line.strip()[:110]))
    if a.basenames or a.docs == "rewrite":
        base_old = collections.Counter(os.path.basename(f) for f in files)
        renamed_base = {os.path.basename(s): os.path.basename(d) for s, d in changed.items()
                        if os.path.basename(s) != os.path.basename(d) and base_old[os.path.basename(s)] == 1
                        and re.search(r"[_.]", os.path.basename(s)[:-4])}
        if renamed_base:
            brx = re.compile(r"(?<![A-Za-z0-9_./-])(%s)(?![A-Za-z0-9_-])" % "|".join(re.escape(k) for k in sorted(renamed_base, key=len, reverse=True)))
            cnt = collections.Counter()
            for f in files:
                if f.endswith(".md") and f not in SKIP_PATH_REWRITE:
                    t = cc.read(f)
                    for m in brx.finditer(t):
                        cnt[f] += 1
                        if a.docs == "rewrite":
                            edits[f].append((m.start(1), m.end(1), renamed_base[m.group(1)]))
            print("bare file names in docs: %d in %d files, %s" % (sum(cnt.values()), len(cnt), "rewritten" if a.docs == "rewrite" else "listed"))
            for f, n in sorted(cnt.items(), key=lambda x: -x[1])[:a.list]:
                print("      %4d  %s" % (n, f))

    nedit = sum(len(v) for v in edits.values())
    print("\n%d edits in %d files, %d git mv" % (nedit, len(edits), len(changed)))
    if a.apply:
        for f, es in edits.items():
            text = cc.read(f)
            seen, out, pos = set(), [], 0
            for s, e, t in sorted(set(es)):
                if s < pos:
                    continue
                out.append(text[pos:s])
                out.append(t)
                pos = e
            out.append(text[pos:])
            cc.write(f, "".join(out))
        for s, d in sorted(changed.items()):
            os.makedirs(os.path.dirname(os.path.join(cc.ROOT, d)), exist_ok=True)
            cc.run(["git", "mv", s, d])
        # empty folders left behind
        for s in plan.folder_moves:
            p = os.path.join(cc.ROOT, s)
            for dp, dn, fn in sorted(os.walk(p, topdown=False)):
                if not os.listdir(dp):
                    os.rmdir(dp)
        if a.mark_applied and used_rows:
            keys = {(r["kind"], r["scope"], r["old_name"], r["old_file"]) for r in used_rows}
            for r in rows:
                if (r["kind"], r["scope"], r["old_name"], r["old_file"]) in keys:
                    r["status"] = "applied"
            nm.save_map(rows, a.map)
        print("applied; run `git diff -M --stat`: only renames and the lines above should show")
    return 0


if __name__ == "__main__":
    sys.exit(main())
