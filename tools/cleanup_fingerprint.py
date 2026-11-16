#!/usr/bin/env python3
"""A name-masked fingerprint of the compiled code: a pure rename or move says `identical`, a code change says `differs`.

The facelift's strict check for waves 1 and 2 (docs/after-finishing/cleanup-plan.md, 7.3; docs/after-finishing/facelift-tools.md):

    tools/cleanup_fingerprint.py snapshot before.json            fingerprint the objects of the current build
    <rename, move, rebuild: ninja -C engine/build -j2>
    tools/cleanup_fingerprint.py snapshot after.json
    tools/cleanup_fingerprint.py compare before.json after.json [--map docs/names.csv]    exit 1 on `differs`
    tools/cleanup_fingerprint.py compare before.json after.json --by-function --scope Rabbids/Behaviours/    a merge or
        a rewrite that changes the translation units: the multiset of function hashes of the scope, below

What is fingerprinted: every `.o` of the build's own targets (`CMakeFiles/<target>.dir/...`; `--deps` adds the
third-party ones), disassembled by Xcode's llvm-objdump (`-d -r`: instructions and relocations with their symbol
names). Per function the instruction text is kept, with
  - absolute addresses and raw bytes removed, branch targets inside the function kept as offsets;
  - the function's own name and every symbol it refers to replaced: a data or global reference by the order of first
    appearance in that function (S1, S2...), a call by what the callee is: the structural hash of the callee's body
    when the project defines it (so a call to a renamed function still matches, and a call retargeted to a different
    function does not), the demangled name with every identifier that is not `std::` masked when it is external
    (libc/libc++ names are kept: they cannot be renamed by us);
  - compiler-made labels (`ltmp3`, `l_.str.2`, `LCPI0_1`) kept: they are numbered, not named.
A function's fingerprint is the SHA-1 of that text. A translation unit is the multiset of its functions' fingerprints
plus the sizes of its sections; two builds are `identical` when every object matches that way, the objects being paired
by source path (through the move map when files moved) or, for an unpaired object, by content.

Limits, so nobody over-trusts it:
  - it sees the compiled code, not the source: a change that compiles to the same instructions (a comment, a renamed
    local, a reordered declaration) is `identical`, which is the point; a reordering of statements that the optimiser
    emits identically too;
  - a call retargeted to another function with the same body, or a data reference swapped for another of the same
    shape, is not seen (only the order of first appearance of data symbols is kept);
  - section sizes change when a name is in the data (a type's RTTI name, `__func__`, a string the code builds): a rename
    of a polymorphic type shows `identical` code with `sections differ`, listed apart; a string whose text mentions the
    old name is the program's own and is for the reviewer;
  - merged or split translation units (waves 4 to 6) legitimately differ: the compare then says so per object, and
    `tools/regress.sh` is the check; `compare --by-function` is the compare for them (below);
  - the optimiser can make different inlining decisions when a function moves between translation units; renames never
    do;
  - the build must be the same configuration for both snapshots (the same compiler, flags and build type).

`compare --by-function` (waves 4 and 5, the merges): the objects of a folder are re-cut by a merge, so they cannot be
paired; the functions are. Every function of the objects whose source path contains a `--scope` text (`--before-scope`
and `--after-scope` when the folder or the file names changed) is one hash in a multiset, and the two multisets are
compared. A function that is in both snapshots with the same hash is fine. What is left is matched by its demangled name
(a merge renames nothing):
  - CHANGED: the name is on both sides with different hashes. Either a callee's hash chain reached it in another order
    (the known artefact of this tool: most CHANGED functions are that), or the optimiser inlined differently now that
    callees are in the same translation unit, or the code is different. Judge it by assembly
    (`tools/cleanup_asm_compare.py --merged`), never by this list alone;
  - DISAPPEARED / APPEARED: a name that is on one side only (a function the optimiser dropped or kept, or a name that
    was changed on purpose).
The verdict is IDENTICAL when both lists are empty, else LISTED (exit 1: the list is for judging, it is not a failure
by itself). Objects outside the scope that are present in both snapshots under one key are compared the same way and
only counted (callers whose callee hash chains moved).
"""
import argparse
import collections
import concurrent.futures
import hashlib
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402

KEEP_IDENT = set(cc.CPP_KEYWORDS) | {"std", "operator", "nullptr_t", "size_t", "ptrdiff_t", "basic_string", "char_traits"}
RX_FUNC = re.compile(r"^[0-9a-f]+ <(.+)>:$")
RX_INSN = re.compile(r"^\s+[0-9a-f]+:\s+(.*)$")
RX_RELOC = re.compile(r"^\s+[0-9a-f]+:\s+(ARM64_RELOC_\w+|X86_64_RELOC_\w+|GENERIC_RELOC_\w+)\s*(.*)$")
RX_TARGET = re.compile(r"0x[0-9a-f]+ <([^>+]+)(\+0x[0-9a-f]+)?>")
RX_LOCAL = re.compile(r"^(ltmp\d+|l_\.str.*|lCPI.*|LCPI.*|L_.*|l___.*|LBB.*)$")


def tool(name):
    return cc.run(["xcrun", "-f", name]).strip()


def objects(build_dir, deps=False, only=""):
    """(key, path) of the objects the build's own targets produce. The list comes from compile_commands.json, so an
    object left over from a source that was renamed or removed is not counted; without it the folders are walked."""
    out = []
    cdb = os.path.join(build_dir, "compile_commands.json")
    if os.path.exists(cdb):
        with open(cdb) as f:
            for e in json.load(f):
                p = e.get("output")
                if not p:
                    continue
                p = p if os.path.isabs(p) else os.path.join(e["directory"], p)
                if os.path.exists(p) and "/CMakeFiles/" in p and (deps or "/_deps/" not in p):
                    out.append((tu_key(build_dir, p), p))
    else:
        root = os.path.join(build_dir, "CMakeFiles")
        for dp, dn, fn in os.walk(root):
            for f in fn:
                if f.endswith(".o"):
                    p = os.path.join(dp, f)
                    out.append((tu_key(build_dir, p), p))
    return sorted(set((k, p) for k, p in out if only in k))


def tu_key(build_dir, path):
    if "/_deps/" in path:
        return os.path.relpath(path, build_dir)
    rel = os.path.relpath(path, os.path.join(build_dir, "CMakeFiles"))
    target, _, rest = rel.partition(".dir/")
    return target + ":" + re.sub(r"\.o$", "", rest)


def positional(syms):
    """Return a function that numbers symbols by first appearance."""
    ids = {}

    def f(s):
        if s not in ids:
            ids[s] = len(ids) + 1
        return "S%d" % ids[s]
    return f


def parse_object(objdump, path):
    """[(name, lines, relocs)] where lines are normalised instruction strings and relocs [(kind, symbol)] in order;
    relocation lines are kept in `lines` as ('R', kind, symbol) so a symbol sits where its instruction is."""
    text = cc.run([objdump, "-d", "-r", "--no-show-raw-insn", path], check=False)
    funcs = []
    cur = None
    for line in text.split("\n"):
        m = RX_FUNC.match(line)
        if m:
            cur = {"name": m.group(1), "lines": []}
            funcs.append(cur)
            continue
        if cur is None:
            continue
        m = RX_RELOC.match(line)
        if m:
            cur["lines"].append(("R", m.group(1), m.group(2).strip()))
            continue
        m = RX_INSN.match(line)
        if m:
            cur["lines"].append(("I", m.group(1).strip()))
    return funcs


def sections(otool, path):
    out = cc.run([otool, "-l", path], check=False)
    secs = {}
    name = None
    for line in out.split("\n"):
        line = line.strip()
        if line.startswith("sectname"):
            name = line.split()[1]
        elif line.startswith("segname") and name:
            seg = line.split()[1]
            name = seg + "," + name
        elif line.startswith("size") and name:
            try:
                if not name.startswith("__DWARF"):  # debug info holds paths and names: not compared
                    secs[name] = int(line.split()[1], 16)
            except ValueError:
                pass
            name = None
    return secs


def real_names(nm_tool, path):
    """{offset: name} of the defined text symbols (objdump labels the first function `ltmp0`)."""
    out = cc.run([nm_tool, "-n", "-U", path], check=False)
    d = {}
    for line in out.split("\n"):
        p = line.split()
        if len(p) == 3 and p[1] in ("T", "t") and not RX_LOCAL.match(p[2]):
            d.setdefault(int(p[0], 16), p[2])
    return d


def body_text(f, own, sym_text):
    """The function as text with symbols replaced by `sym_text(symbol, relocation kind)`."""
    out = []
    pos = positional(None)
    for item in f["lines"]:
        if item[0] == "I":
            ins = RX_TARGET.sub(lambda m: "@" + ("" if m.group(1) in (own, ) or RX_LOCAL.match(m.group(1)) else "X") + (m.group(2) or ""), item[1])
            out.append(ins)
        else:
            _, kind, sym = item
            if not sym or re.fullmatch(r"0x[0-9a-f]+", sym):
                out.append("  " + kind + " " + sym)
            else:
                out.append("  " + kind + " " + ("SELF" if sym == own else sym_text(sym, kind, pos)))
    return "\n".join(out)


def skeleton(demangled):
    """A demangled external name with every identifier masked except std's and the language's."""
    out, prev = [], ""
    for tok in re.split(r"([A-Za-z_]\w*)", demangled):
        if re.fullmatch(r"[A-Za-z_]\w*", tok or ""):
            keep = tok in KEEP_IDENT or tok.startswith("__") or prev.rstrip().endswith("std::") or prev.rstrip().endswith("__1::")
            out.append(tok if keep else "_")
        else:
            out.append(tok)
        prev = "".join(out)[-12:]
    return "".join(out)


def sha(s):
    return hashlib.sha1(s.encode("utf-8", "replace")).hexdigest()[:16]


def demangle_all(names):
    names = [n for n in names if n.startswith("__Z")]
    if not names:
        return {}
    out = cc.run(["c++filt", "-_"], input="\n".join(names), check=False).split("\n")
    return dict(zip(names, out))


def snapshot(build_dir, jobs, deps, only, progress=True, order=None):
    """order: a function key -> sort position, to process the objects in the order of an earlier snapshot (see --like)."""
    objdump, otool, nm_tool = tool("llvm-objdump"), tool("otool"), tool("nm")
    objs = objects(build_dir, deps, only)
    if order:
        objs.sort(key=lambda kp: (order(kp[0]), kp[0]))

    def work(item):
        key, path = item
        funcs = parse_object(objdump, path)
        names = None
        for f in funcs:
            if re.fullmatch(r"ltmp\d+", f["name"]):
                if names is None:
                    names = real_names(nm_tool, path)
                f["name"] = names.get(0, f["name"])
        return key, funcs, sections(otool, path)

    tus = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        for i, (key, funcs, secs) in enumerate(ex.map(work, objs)):
            tus[key] = {"funcs": funcs, "sections": secs}
            if progress and i % 200 == 0:
                print("  read %d / %d objects" % (i, len(objs)), file=sys.stderr)
    # pass 1: the structural hash of every function (all symbols positional)
    h0 = {}
    for key, tu in tus.items():
        for f in tu["funcs"]:
            f["h0"] = sha(body_text(f, f["name"], lambda s, k, pos: pos(s)))
            h0.setdefault(f["name"], f["h0"])
    ext = set()
    for tu in tus.values():
        for f in tu["funcs"]:
            for it in f["lines"]:
                if it[0] == "R" and it[2] and it[2] not in h0:
                    ext.add(it[2])
    dem = demangle_all(ext)

    def sym_text(sym, kind, pos):
        if "BRANCH" in kind or "CALL" in kind or kind.endswith("PLT32"):
            if sym in h0:
                return "D:" + h0[sym]
            return "X:" + (skeleton(dem[sym]) if sym in dem else sym)
        if RX_LOCAL.match(sym):
            return sym
        if sym.startswith("__ZTV"):
            return "VTABLE:" + pos(sym)
        return pos(sym)

    out = {}
    for key, tu in tus.items():
        fp = collections.Counter()
        names = {}
        for f in tu["funcs"]:
            h = sha(body_text(f, f["name"], sym_text))
            fp[h] += 1
            names.setdefault(h, []).append(dem.get(f["name"]) or f["name"])
        out[key] = {"functions": dict(fp), "names": {h: n[0] for h, n in names.items()}, "sections": tu["sections"],
                    "count": len(tu["funcs"])}
    return out


def key_source(key):
    """'rabbids:src/rabbids/music/music_player.cpp' -> 'engine/src/rabbids/...'"""
    target, _, rest = key.partition(":")
    return "engine/" + rest if rest.startswith("src/") else rest


# Objects that embed the commit hash, the build date and the dirty flag (host/overlay/build_info.cmake): their code
# differs between any two builds of different commits and is not the program's logic.
BUILD_STAMP = ("host/overlay/build_info", "host/overlay/status_overlay", "Host/overlay/build_info", "Host/overlay/status_overlay",
               "Host/Overlay/BuildInfo", "Host/Overlay/StatusOverlay", "Host/Overlay/build_info", "Host/Overlay/status_overlay")


def compare(a, b, moves, ignore=BUILD_STAMP):
    """moves: {old source path: new source path}. Returns (report lines, verdict)."""
    ta, tb = a["tus"], b["tus"]
    by_src_b = {}
    for k in tb:
        by_src_b[(k.partition(":")[0], key_source(k))] = k
    pairs, unmatched_a = [], []
    used = set()
    for k in ta:
        target = k.partition(":")[0]
        src = key_source(k)
        want = moves.get(src, src)
        kb = by_src_b.get((target, want))
        if kb:
            pairs.append((k, kb))
            used.add(kb)
        else:
            unmatched_a.append(k)
    unmatched_b = [k for k in tb if k not in used]
    # unpaired objects: pair by identical function multiset
    sig_b = collections.defaultdict(list)
    for k in unmatched_b:
        sig_b[json.dumps(sorted(tb[k]["functions"].items()))].append(k)
    still_a = []
    content_pairs = []
    for k in unmatched_a:
        sig = json.dumps(sorted(ta[k]["functions"].items()))
        if sig_b.get(sig):
            content_pairs.append((k, sig_b[sig].pop()))
        else:
            still_a.append(k)
    still_b = [k for v in sig_b.values() for k in v]
    lines, differs, sect = [], [], []
    for ka, kb in pairs + content_pairs:
        fa, fb = collections.Counter(ta[ka]["functions"]), collections.Counter(tb[kb]["functions"])
        if fa != fb:
            only_a = list((fa - fb).keys())
            only_b = list((fb - fa).keys())
            differs.append((ka, kb, sum((fa - fb).values()), sum((fb - fa).values()),
                            [ta[ka]["names"].get(h, "?") for h in only_a[:3]], [tb[kb]["names"].get(h, "?") for h in only_b[:3]]))
        elif ta[ka]["sections"] != tb[kb]["sections"]:
            sect.append((ka, kb, {s: (ta[ka]["sections"].get(s), tb[kb]["sections"].get(s)) for s in set(ta[ka]["sections"]) | set(tb[kb]["sections"])
                                  if ta[ka]["sections"].get(s) != tb[kb]["sections"].get(s)}))
    total_fa = sum(sum(t["functions"].values()) for t in ta.values())
    total_fb = sum(sum(t["functions"].values()) for t in tb.values())
    lines.append("objects: %d before, %d after; %d paired by path, %d paired by content, %d only before, %d only after"
                 % (len(ta), len(tb), len(pairs), len(content_pairs), len(still_a), len(still_b)))
    lines.append("functions: %d before, %d after" % (total_fa, total_fb))
    stamped = [d for d in differs if any(x in d[1] for x in ignore)]
    differs = [d for d in differs if d not in stamped]
    for ka, kb, na, nb, la, lb in stamped:
        lines.append("ignored (build stamp)  %s" % kb)
    for ka, kb, na, nb, la, lb in differs:
        lines.append("DIFFERS  %s%s: %d functions only before, %d only after   e.g. %s  |  %s"
                     % (ka, "" if ka == kb else " -> " + kb, na, nb, "; ".join(la)[:160], "; ".join(lb)[:160]))
    for ka, kb, d in sect[:20]:
        lines.append("sections differ (names in data: RTTI, strings)  %s: %s" % (kb, ", ".join("%s %s -> %s" % (s, x, y) for s, (x, y) in sorted(d.items()))))
    if len(sect) > 20:
        lines.append("... and %d more objects with differing sections" % (len(sect) - 20))
    for k in still_a:
        lines.append("ONLY BEFORE  " + k)
    for k in still_b:
        lines.append("ONLY AFTER   " + k)
    ok = not differs and not still_a and not still_b
    lines.append("verdict: %s (%d objects with a code difference, %d with only section-size differences, %d unpaired)"
                 % ("IDENTICAL" if ok else "DIFFERS", len(differs), len(sect), len(still_a) + len(still_b)))
    return lines, ok


def scope_functions(tus, scopes, key_filter=None):
    """(Counter of function hashes, {hash: [names]}, [keys]) over the objects whose source path contains one of the
    `scopes` texts (all objects when `scopes` is empty)."""
    total = collections.Counter()
    names = collections.defaultdict(list)
    keys = []
    for k, tu in tus.items():
        src = key_source(k)
        if scopes and not any(s in src for s in scopes):
            continue
        if key_filter and not key_filter(k):
            continue
        keys.append(k)
        for h, n in tu["functions"].items():
            total[h] += n
            nm = tu["names"].get(h, "?")
            if nm not in names[h]:
                names[h].append(nm)
    return total, names, keys


def compare_by_function(a, b, before_scopes, after_scopes, ignore=BUILD_STAMP, show=40):
    """The function-level compare of a merge or a rewrite: returns (report lines, verdict)."""
    ta, tb = a["tus"], b["tus"]
    fa, na, ka = scope_functions(ta, before_scopes)
    fb, nb, kb = scope_functions(tb, after_scopes)
    # a hash is compared by presence: an inline or weak function (a header's, a destructor) is emitted once per
    # translation unit that uses it, so merging units changes how many copies there are, never which functions
    only_a = {h: n for h, n in fa.items() if h not in fb}
    only_b = {h: n for h, n in fb.items() if h not in fa}
    copies = sum(abs(fa[h] - fb[h]) for h in fa if h in fb)
    # the multiset of names left on each side (a name can be there several times: overloads, template instances)
    left_a = collections.Counter()
    left_b = collections.Counter()
    for h, n in only_a.items():
        left_a[na[h][0]] += n
    for h, n in only_b.items():
        left_b[nb[h][0]] += n
    changed = left_a & left_b
    gone = left_a - left_b
    new = left_b - left_a
    lines = ["scope before %s: %d objects, %d functions; after %s: %d objects, %d functions"
             % (list(before_scopes) or "all", len(ka), sum(fa.values()), list(after_scopes) or "all", len(kb),
                sum(fb.values()))]
    lines.append("hashes equal: %d distinct (%d fewer or more copies of an inline function, not listed); "
                 "hashes not equal: %d before, %d after"
                 % (len(set(fa) & set(fb)), copies, sum(only_a.values()), sum(only_b.values())))

    def listing(title, counter):
        for i, (name, n) in enumerate(sorted(counter.items())):
            if i == show:
                lines.append("  ... and %d more %s" % (len(counter) - show, title))
                break
            lines.append("%s  %s%s" % (title, name, "" if n == 1 else "  x%d" % n))

    listing("CHANGED", changed)
    listing("DISAPPEARED", gone)
    listing("APPEARED", new)
    # objects outside the scope, present under one key in both snapshots
    outside = 0
    outside_keys = []
    for k in ta:
        if k not in tb or any(x in k for x in ignore):
            continue
        src = key_source(k)
        if (before_scopes and any(s in src for s in before_scopes)) or (after_scopes and any(s in src for s in after_scopes)):
            continue
        if collections.Counter(ta[k]["functions"]) != collections.Counter(tb[k]["functions"]):
            outside += 1
            outside_keys.append(k)
    if outside:
        lines.append("outside the scope: %d objects (of those in both snapshots) have another multiset, e.g. %s"
                     % (outside, ", ".join(outside_keys[:3])))
    ok = not changed and not gone and not new
    lines.append("verdict: %s (%d changed, %d disappeared, %d appeared by name; judge them with tools/cleanup_asm_compare.py)"
                 % ("IDENTICAL" if ok else "LISTED", sum(changed.values()), sum(gone.values()), sum(new.values())))
    return lines, ok


def moves_from_ledger(path):
    """A move ledger (tools/cleanup_move.py --ledger): `old,new` lines, one per move made; a file moved more than once
    is followed to where it is now."""
    step = {}
    for line in open(path):
        line = line.strip()
        if line and not line.startswith("#"):
            a, b = line.split(",")
            step[a] = b
    out = {}
    for a in step:
        b, n = a, 0
        while b in step and n < 20:
            b, n = step[b], n + 1
        out[a] = b
    return out


def moves_from_map(path):
    import cleanup_names as nm
    out = {}
    if path and os.path.exists(path) and open(path).readline().startswith("engine/src/") and "," in open(path).readline():
        return moves_from_ledger(path)
    if path and os.path.exists(path):
        rows = nm.load_map(path)
        folders = [(r["old_file"].rstrip("/"), r["new_file"].rstrip("/")) for r in rows if r["kind"] == "folder" and r["status"] in ("approved", "applied") and r["new_file"]]
        for r in rows:
            if r["kind"] == "file" and r["status"] in ("approved", "applied") and r["new_file"]:
                out[r["old_file"]] = r["new_file"]
        # files under a moved folder: resolved when the object path is looked up
        out["__folders__"] = folders
    return out


def expand_moves(moves, sources):
    folders = moves.pop("__folders__", [])
    for s in sources:
        if s in moves:
            continue
        for old, new in sorted(folders, key=lambda x: -len(x[0])):
            if s.startswith(old + "/"):
                moves[s] = new + s[len(old):]
                break
    return moves


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("snapshot")
    p.add_argument("out")
    p.add_argument("--build-dir", default=os.path.join(cc.ROOT, "engine", "build"))
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--deps", action="store_true", help="also the third-party objects (SDL, ...)")
    p.add_argument("--only", default="", help="only objects whose key contains this text")
    p.add_argument("--like", default="", help="an earlier snapshot whose object order to follow (needs --map when files moved): "
                   "a function that several objects define (an inline or template function) takes the hash of the first "
                   "definition seen, so a move that re-sorts the objects can change another function's hash, falsely")
    p.add_argument("--map", default="", help="with --like: docs/names.csv or another map whose rows say where sources moved")
    p = sub.add_parser("compare")
    p.add_argument("before")
    p.add_argument("after")
    p.add_argument("--map", default="", help="docs/names.csv: file and folder rows say where sources moved")
    p.add_argument("--ignore", action="append", default=None, help="object key substring to leave out (default: the build-stamp objects)")
    p.add_argument("--by-function", action="store_true", help="compare the multiset of function hashes of a scope instead of pairing "
                   "objects (merged and re-cut translation units); exit 1 when anything is listed")
    p.add_argument("--scope", action="append", default=[], help="with --by-function: a source-path text (`Rabbids/Behaviours/`) "
                   "that selects the objects on both sides")
    p.add_argument("--before-scope", action="append", default=[], help="with --by-function: the scope of the before snapshot only")
    p.add_argument("--after-scope", action="append", default=[], help="with --by-function: the scope of the after snapshot only")
    p.add_argument("--show", type=int, default=40, help="with --by-function: names to list per kind")
    a = ap.parse_args(argv)
    if a.cmd == "snapshot":
        order = None
        if a.like:
            before = json.load(open(a.like))["tus"]
            moves = expand_moves(moves_from_map(a.map), [key_source(k) for k in before])
            position = {}
            for i, k in enumerate(before):
                target = k.partition(":")[0]
                position[(target, moves.get(key_source(k), key_source(k)))] = i
            order = lambda k: position.get((k.partition(":")[0], key_source(k)), len(position))
        tus = snapshot(a.build_dir, a.jobs, a.deps, a.only, order=order)
        with open(a.out, "w") as f:
            json.dump({"version": 1, "tus": tus}, f)
        print("%d objects, %d functions -> %s" % (len(tus), sum(t["count"] for t in tus.values()), a.out))
        return 0
    A, B = json.load(open(a.before)), json.load(open(a.after))
    if a.by_function:
        lines, ok = compare_by_function(A, B, tuple(a.scope + a.before_scope), tuple(a.scope + a.after_scope),
                                        tuple(a.ignore) if a.ignore is not None else BUILD_STAMP, a.show)
        print("\n".join(lines))
        return 0 if ok else 1
    moves = moves_from_map(a.map)
    moves = expand_moves(moves, [key_source(k) for k in A["tus"]])
    lines, ok = compare(A, B, moves, tuple(a.ignore) if a.ignore is not None else BUILD_STAMP)
    print("\n".join(lines))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
