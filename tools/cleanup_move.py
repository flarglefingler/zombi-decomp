#!/usr/bin/env python3
"""Move files and folders with their references: `git mv`, `#include` lines, CMake lists, scripts and docs.

The move half of the facelift (docs/after-finishing/cleanup-plan.md, 7 and wave 1; docs/after-finishing/facelift-tools.md).
Symbols are renamed by tools/cleanup_rename.py; this moves the places they live in.

    tools/cleanup_move.py --dry-run                       every approved file/folder row of docs/names.csv
    tools/cleanup_move.py --apply [--mark-applied]
    tools/cleanup_move.py --dry-run --move SRC DST [--move SRC DST ...]      an ad hoc move (repo-relative paths)
    tools/cleanup_move.py ... --docs rewrite --comments rewrite              also fix paths in docs / source comments
    tools/cleanup_move.py ... --moves-file FILE                              many file-level moves, one `old,new` per line
    tools/cleanup_move.py ... --via-temp                                     allow case-only renames (below)

What it does, in this order:
  1. The plan: every tracked file under a moved folder moves with it; a file row names the file's final path (so it
     wins over a folder row above it). Refused: a destination that exists, a case-only rename (macOS and Windows file
     systems are case-insensitive: the plan never renames `mth` to `MTH`), two sources for one destination.
  2. `#include "x"` lines. An include is resolved the way the compiler does (the includer's folder, then the include
     roots of CMakeLists.txt: `engine/src`, `engine/src/LyN`, `engine/src/Host`
     and the gamecode's aliases `Abi/ Gear/ Rabbids/`); when its target or its includer moves, the line is
     rewritten in the style it had (same root when that still holds, else the first root the new path is under, a
     relative include stays relative). A root that is itself a moved folder moves with it. `--roots-file` replaces the
     root table (JSON, [[prefix, dir], ...]).
  3. Path mentions in the text files that name paths: CMake (`src/lyn/big/lzo.cpp`), `tools/*.py`, `*.sh` (the
     regress boundary check), `*.md`, data tables. A path is found in its repo-relative form, without `engine/`,
     without `engine/src/`, and in every include-root form (`rabbids/music/music_player.h`), whole-path (a name that
     continues is not a match). Docs and source comments are only rewritten with `--docs rewrite` / `--comments
     rewrite`; with `report` they are listed. docs/names.csv is never touched (it records the old paths).
  3b. `--via-temp` (wave 2c, target-structure.md 3.4): macOS file systems are case-insensitive, so `lyn` to `LyN` is
     refused unless asked for. With the option the case-only renames are made in two `git mv`s with a temporary name
     (`x` to `x.zdtmp` to `X`; git records one rename): the folders first, top-down (they are found from the file
     moves: a folder whose whole path differs from its new path only in case), then the files. Every other case-only
     refusal stays: a case-only rename without the option, two sources for one destination (case-insensitively), a
     destination that exists. The include roots follow a renamed folder, and so do the root-prefixed spellings
     (`abi/x.h` becomes `Abi/x.h`). `--ledger FILE` appends every move made, `old,new`, for the fingerprint's map.
  4. What it cannot see, listed for the hand: a folder named as a bare word in a CMake list (`foreach(dir abi core ...)`),
     a mention of a parent folder of a moved folder (`engine/src/rabbids/**/*` in regress.sh), a path assembled from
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
TEXT_EXTS = (".md", ".py", ".sh", ".txt", ".csv", ".cmake", ".json", ".hlsl", ".hlsli", ".yml", ".yaml", ".toml", ".plist", ".in")
SKIP_PATH_REWRITE = ("docs/names.csv",)  # it records the old paths
SKIP_PATH_PREFIXES = ("tools/cleanup_", "tools/test_cleanup", "tools/check_doc_paths", "tools/check_comment_preservation")  # their examples


def default_roots():
    """The include roots as (prefix, directory) pairs (engine/CMakeLists.txt)."""
    roots = [("", "engine/src"), ("", "engine/src/LyN")]
    roots += [("", "engine/src/Host")]
    roots += [("Abi/", "engine/src/Abi"), ("Gear/", "engine/src/Gear"), ("Rabbids/", "engine/src/Rabbids")]
    return roots


def case_only_dirs(moves):
    """The folders (old path, new path) that `moves` rename in case only: a folder whose path, up to some depth, is the
    same as the new path up to that depth in all but case. Deepest last, so a parent is renamed before its children
    (a child's old path is then written with the parent's new spelling by `current_path`)."""
    out = {}
    for s, d in moves.items():
        sp, dp = s.split("/")[:-1], d.split("/")[:-1]
        for k in range(1, min(len(sp), len(dp)) + 1):
            a, b = "/".join(sp[:k]), "/".join(dp[:k])
            if a.lower() != b.lower():
                break
            if a != b:
                out[a] = b
    # two spellings of one folder would be a plan the file system cannot carry out
    seen = {}
    for a, b in out.items():
        if seen.setdefault(a.lower(), b) != b:
            raise ValueError("%s is renamed to two spellings (%s and %s)" % (a, seen[a.lower()], b))
    return sorted(out.items(), key=lambda x: (x[0].count("/"), x[0]))


class Plan:
    def __init__(self, moves, roots, files, via_temp=False):
        self.via_temp = via_temp
        self.case_dirs = []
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
        self.roots_new = self.new_roots(roots)

    def new_roots(self, roots):
        """The include roots after the moves: the directory follows its folder, and a root-prefix that is the old
        folder's name (`abi/`) takes the new one (`Abi/`) when the folder was renamed (a folder row or --via-temp)."""
        out = []
        for p, d in roots:
            nd = self.mapped_dir(d)
            np_ = p
            if p and nd != d and p == os.path.basename(d) + "/":
                np_ = os.path.basename(nd) + "/"
            out.append((np_, nd))
        return out

    def mapped(self, path):
        return self.moves.get(path, path)

    def set_case_dirs(self):
        """With --via-temp: the case-only folder renames the file moves imply (see case_only_dirs)."""
        self.case_dirs = case_only_dirs({s: d for s, d in self.moves.items() if s != d}) if self.via_temp else []
        self.roots_new = self.new_roots(self.roots_old)

    def mapped_dir(self, d):
        for src, dst in sorted(self.case_dirs, key=lambda x: -len(x[0])):
            if d == src or d.startswith(src + "/"):
                return dst + d[len(src):]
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
            if d.lower() in dest and dest[d.lower()] != s:
                errors.append("%s and %s both move to %s (case-insensitively)" % (s, dest[d.lower()], d))
            dest[d.lower()] = s
            if s.lower() == d.lower() and s != d and not self.via_temp:
                errors.append("%s -> %s is a case-only rename" % (s, d))
        for s, d in self.folder_moves.items():
            if s.lower() == d.lower() and s != d and not self.via_temp:
                errors.append("folder %s -> %s is a case-only rename" % (s, d))
        return errors


def whole_dir_moves(moves, files):
    """{old folder: new folder} for every folder under engine/src that moves whole: the files directly in it all move to
    one new folder, and so do its sub-folders' new places (a sub-folder may be renamed: `slib` to `SLib`, `gpu_sprite`
    to `GpuSprite`). A folder that is spread over several new folders (a gamecode family) is not in the result."""
    direct = collections.defaultdict(set)  # folder -> {new folder of each file directly in it}
    children = collections.defaultdict(set)
    for f in files:
        if not f.startswith("engine/src/"):
            continue
        d = os.path.dirname(f)
        direct[d].add(os.path.dirname(moves.get(f, f)))
        while d.count("/") > 2:
            parent = os.path.dirname(d)
            children[parent].add(d)
            d = parent
    memo = {}

    def newdir(d):
        if d in memo:
            return memo[d]
        memo[d] = None
        news = set(direct.get(d, ()))
        for c in children.get(d, ()):
            nc = newdir(c)
            if nc is None:
                return None
            news.add(os.path.dirname(nc))
        memo[d] = news.pop() if len(news) == 1 else None
        return memo[d]
    out = {}
    for d in set(direct) | set(children):
        n = newdir(d)
        if n and n != d:
            out[d] = n
    return out


def current_path(path, done_dirs):
    """`path` (spelled as before any move) after the folder renames in `done_dirs` [(old, new), ...] have been made:
    the longest renamed folder that is a prefix of it gives its new spelling (each `new` is a whole path)."""
    best = None
    for old, new in done_dirs:
        if (path == old or path.startswith(old + "/")) and (best is None or len(old) > len(best[0])):
            best = (old, new)
    return best[1] + path[len(best[0]):] if best else path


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
        p_new, d_new = roots_new[roots_old.index(how)]
        if target_new.startswith(d_new + "/"):
            return p_new + target_new[len(d_new) + 1:]
    for p, dd in roots_new:
        if target_new.startswith(dd + "/") and dd != "engine/src/Host":
            return p + target_new[len(dd) + 1:]
    for p, dd in roots_new:
        if target_new.startswith(dd + "/"):
            return p + target_new[len(dd) + 1:]
    return None


# Roots that only the docs and comments spell paths from (the include roots serve the compiler): the gamecode's folder,
# so `flow/cheat_gate.cpp` is `Rabbids/Flow/cheat_gate.cpp` after the move; its reflection reader is `reflx/reflection.h`
MENTION_ROOTS = [("", "engine/src/Rabbids"), ("", "engine/src/Rabbids/Reflection")]


def spellings(old, new, roots_old, roots_new):
    """(old spelling, new spelling) pairs of a path as a text may write it: repo-relative, without `engine/`, without
    `engine/src/`, and relative to each include root."""
    out = [(old, new)]
    for strip in ("engine/", "engine/src/"):
        if old.startswith(strip):
            out.append((old[len(strip):], new[len(strip):] if new.startswith(strip) else new))
    for (prefix, od), (nprefix, nd) in zip(roots_old, roots_new):
        if old.startswith(od + "/"):
            out.append((prefix + old[len(od) + 1:], (nprefix + new[len(nd) + 1:]) if new.startswith(nd + "/") else new))
    for prefix, od in MENTION_ROOTS:
        if old.startswith(od + "/") and "/" in old[len(od) + 1:]:
            out.append((old[len(od) + 1:], new[len(od) + 1:] if new.startswith(od + "/") else new))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--dry-run", action="store_true")
    g.add_argument("--apply", action="store_true")
    ap.add_argument("--map", default=nm.NAMES_CSV)
    ap.add_argument("--move", nargs=2, action="append", metavar=("SRC", "DST"), default=[])
    ap.add_argument("--path", action="append", default=[], help="only map rows whose old_file is under this prefix")
    ap.add_argument("--moves-file", help="a text file of file-level moves, one `old,new` per line (repo-relative paths)")
    ap.add_argument("--via-temp", action="store_true", help="allow case-only renames: a folder or file goes through a temporary name")
    ap.add_argument("--ledger", help="append every move made (`old,new`) to this file")
    ap.add_argument("--skip-rewrite", action="append", default=[], help="a path prefix whose text is left alone (a plan that records old paths)")
    ap.add_argument("--folders", action="store_true", help="also rewrite mentions of a folder that moves whole (`engine/src/lyn/mot` or `src/lyn/mot`, with or without a trailing slash)")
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
    if a.moves_file:
        with open(a.moves_file) as f:
            for line in f:
                line = line.strip()
                if line and not line.startswith("#"):
                    old, new = line.split(",")
                    moves.append((old, new))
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
    plan = Plan(folder_moves, roots, files, via_temp=a.via_temp)
    for s, d in file_moves:
        plan.moves[s] = d
    try:
        plan.set_case_dirs()
    except ValueError as e:
        print("ERROR  %s" % e)
        return 1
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
    # a path is found as a whole token (a lookup, not one alternation of thousands of names): the text before it is not
    # part of a path and the text after it does not continue it; a file path keeps its extension, so a trailing "." of
    # a sentence is not part of it
    dir_variants = {}
    if a.folders:
        for dold, dnew in whole_dir_moves(plan.moves, files).items():
            if not dold.startswith("engine/"):
                continue
            dir_variants.setdefault(dold, dnew)
            dir_variants.setdefault(dold[len("engine/"):], dnew[len("engine/"):])
            # relative to an include root, when that takes two or more segments (a bare module name is ambiguous in prose)
            for (prefix, rd), (nprefix, nrd) in zip(roots, plan.roots_new):
                if dold.startswith(rd + "/") and dnew.startswith(nrd + "/") and "/" in dold[len(rd) + 1:]:
                    dir_variants.setdefault(prefix + dold[len(rd) + 1:], nprefix + dnew[len(nrd) + 1:])
    token_rx = re.compile(r"(?<![A-Za-z0-9_./~-])[A-Za-z0-9_][A-Za-z0-9_.+/-]*")
    mention_counts = collections.defaultdict(collections.Counter)

    def mention_hits(text):
        for m in token_rx.finditer(text):
            tok = m.group(0)
            for cut in (len(tok), len(tok.rstrip("."))):
                if cut and tok[:cut] in variants:
                    yield m.start(), m.start() + cut, tok[:cut]
                    break
                t2 = tok[:cut].rstrip("/")
                if t2 in dir_variants and cut:
                    yield m.start(), m.start() + len(t2), t2
                    break
    for f in files:
        is_src = f.endswith(cc.SOURCE_EXTS)
        is_text = f.endswith(TEXT_EXTS) or os.path.basename(f) == "CMakeLists.txt"
        if f in SKIP_PATH_REWRITE or f.startswith(SKIP_PATH_PREFIXES + tuple(a.skip_rewrite)) or not (is_src or is_text):
            continue
        text = cc.read(f)
        cat = "docs" if f.endswith(".md") else ("comments" if is_src else "scripts")
        mode = a.docs if cat == "docs" else (a.comments if cat == "comments" else "rewrite")
        for start, end, tok in mention_hits(text):
            if is_src and re.match(r"\s*#\s*include", text[text.rfind("\n", 0, start) + 1:]):
                continue  # an include line: handled above
            mention_counts[cat][f] += 1
            if mode == "rewrite":
                edits[f].append((start, end, variants[tok] if tok in variants else dir_variants[tok]))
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
                    if re.search(r"(?<![A-Za-z0-9_./-])" + re.escape(parent) + r"(?![A-Za-z0-9_-])", line) and not any(True for _ in mention_hits(line)):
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
                if f.endswith(".md") and f not in SKIP_PATH_REWRITE and not f.startswith(tuple(a.skip_rewrite)):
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
        # the case-only folders first, through a temporary name (target-structure.md 3.4); a child's path is then
        # written with its parent's new spelling
        done_dirs = []
        for old, new in plan.case_dirs:
            cur = current_path(old, done_dirs)
            tmp = cur + ".zdtmp"
            cc.run(["git", "mv", cur, tmp])
            cc.run(["git", "mv", tmp, new])
            done_dirs.append((old, new))
        for s, d in sorted(changed.items()):
            cur = current_path(s, done_dirs)
            if cur == d:
                pass
            elif cur.lower() == d.lower():
                tmp = cur + ".zdtmp"
                cc.run(["git", "mv", cur, tmp])
                cc.run(["git", "mv", tmp, d])
            else:
                os.makedirs(os.path.dirname(os.path.join(cc.ROOT, d)), exist_ok=True)
                cc.run(["git", "mv", cur, d])
        if a.ledger:
            with open(a.ledger, "a") as f:
                for s, d in sorted(changed.items()):
                    f.write("%s,%s\n" % (s, d))
        # empty folders left behind: the old parents of the files that moved (and the folder rows' trees)
        for s in {os.path.dirname(x) for x in changed}:
            d = os.path.join(cc.ROOT, s)
            while d.startswith(cc.ROOT + os.sep) and os.path.isdir(d) and not os.listdir(d):
                os.rmdir(d)
                d = os.path.dirname(d)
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
