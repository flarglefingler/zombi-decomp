#!/usr/bin/env python3
"""Readability measurements for the cleanup (docs/after-finishing/cleanup-plan.md, section 1).

Reads engine/src (and, for the file census, tools/) and prints Markdown tables per area: files, lines,
file sizes, over-fragmentation, function lengths, identifier lengths and abbreviations, naming style
mix, comment density, header sizes, classes per file, include cycles and boundary breaks.

    tools/cleanup_measure.py                 all tables
    tools/cleanup_measure.py --area gamecode all tables, gamecode only (its subfolders)
    tools/cleanup_measure.py --json out.json the numbers as JSON too

The function finder and the identifier scan are token heuristics (no compiler), good to a few percent:
they are for before/after comparison between waves, not for exact counts. Read-only; no dependencies.
"""
import argparse
import collections
import json
import os
import re
import statistics
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SRC = os.path.join(ROOT, "engine", "src")
EXTS = (".h", ".cpp", ".mm", ".hpp", ".inl")

KEYWORDS = set(
    """alignas alignof and asm auto bool break case catch char class const consteval constexpr constinit
    const_cast continue decltype default delete do double dynamic_cast else enum explicit export extern false
    float for friend goto if inline int long mutable namespace new noexcept nullptr operator or private protected
    public register reinterpret_cast return short signed sizeof static static_assert static_cast struct switch
    template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile
    while override final define include pragma ifdef ifndef endif elif defined once""".split()
)
ALIASES = set("f32 f64 i8 i16 i32 i64 u8 u16 u32 u64 std".split())  # the project's own type names and std are not abbreviations
ABBREVIATIONS = """p q r s t v w idx tmp ptr cnt chk mgr buf len res ret val cur prev num str msg ctx cfg pm gm
    hdr ofs off src dst dt tt sz sel obj ent act mat mdf lvl pos vel rot dir cb fn arg args ev evt desc info
    inst mtx vec""".split()

RE_BLOCK = re.compile(r"/\*.*?\*/", re.S)
RE_STR = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'')
RE_IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
RE_TYPE = re.compile(r"\b(?:class|struct|union|enum(?:\s+class|\s+struct)?)\s+(?:\[\[[^\]]*\]\]\s*)?([A-Za-z_]\w*)[^;{(]*\{")
RE_NS = re.compile(r"\bnamespace\s+([A-Za-z_][\w:]*)\s*\{")
RE_MACRO = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)", re.M)
RE_INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)


def style(name):
    """Classify one identifier's naming style."""
    n = name.strip("_")
    if n.startswith("zd_"):
        n = n[3:]
        prefix = "zd_"
    else:
        prefix = ""
    if not n:
        return "other"
    if len(n) == 1:
        return prefix + "single"
    if n.isupper() or re.fullmatch(r"[A-Z0-9_]+", n):
        return prefix + "UPPER"
    if re.fullmatch(r"k[A-Z]\w*", n):
        return prefix + "kConstant"
    if "_" in n:
        if n[0].islower():
            return prefix + "snake_case"
        return prefix + "Mixed_Case"
    if n[0].islower():
        return prefix + ("camelCase" if any(c.isupper() for c in n) else "oneword")
    return prefix + "PascalCase"


def strip(text):
    """Return (code, comment_lines): comments and string contents removed, line count preserved."""
    ncomment = set()

    def blank_block(m):
        s = m.group(0)
        start = text.count("\n", 0, m.start())
        for i, _ in enumerate(s.split("\n")):
            ncomment.add(start + i)
        return re.sub(r"[^\n]", " ", s)

    t = RE_BLOCK.sub(blank_block, text)
    lines = t.split("\n")
    out = []
    for i, line in enumerate(lines):
        # line comments: find // outside strings
        j = 0
        cut = None
        in_s = None
        while j < len(line):
            c = line[j]
            if in_s:
                if c == "\\":
                    j += 1
                elif c == in_s:
                    in_s = None
            elif c in "\"'":
                in_s = c
            elif c == "/" and line[j : j + 2] == "//":
                cut = j
                break
            j += 1
        if cut is not None:
            ncomment.add(i)
            line = line[:cut]
        out.append(RE_STR.sub('""', line))
    return "\n".join(out), ncomment


def find_functions(code):
    """Heuristic function-definition finder: list of (name, first_line, last_line, params_text)."""
    return [f[:4] for f in find_functions_ex(code)]


def find_functions_ex(code):
    """As find_functions, plus the enclosing type's name as a fifth element ("" outside a type)."""
    funcs = []
    stack = []  # (kind, start_offset, line)
    stmt_start = 0
    line_of = []
    pos = 0
    # line number at each offset by lazy counting
    nl = [i for i, c in enumerate(code) if c == "\n"]
    import bisect

    def line_at(off):
        return bisect.bisect_right(nl, off)

    i = 0
    n = len(code)
    in_pp = False
    while i < n:
        c = code[i]
        if c == "#" and code[stmt_start:i].strip() == "":
            # preprocessor line: skip it entirely (with continuations)
            j = i
            while j < n and code[j] != "\n":
                if code[j] == "\\" and j + 1 < n and code[j + 1] == "\n":
                    j += 1
                j += 1
            i = j
            stmt_start = i
            continue
        if c == ";":
            stmt_start = i + 1
        elif c == "{":
            head = code[stmt_start:i]
            hs = head.strip()
            parent = stack[-1][0] if stack else "ns"
            kind = "other"
            if re.search(r"\bnamespace\b", hs) or re.match(r'extern\s*""', hs):
                kind = "ns"
            elif re.match(r"(template\s*<[^>]*>\s*)?(typedef\s+)?(class|struct|union|enum)\b", hs) and "(" not in hs.split("{")[0].split(":")[0]:
                kind = "type"
            elif parent in ("ns", "type") and ")" in hs and not hs.endswith("="):
                kind = "func"
            stack.append([kind, i, line_at(i), hs])
            stmt_start = i + 1
        elif c == "}":
            if stack:
                kind, off, ln, hs = stack.pop()
                if kind == "func":
                    m = re.search(r"([~\w:]+|operator\s*[^\s(]+)\s*\(", hs)
                    name = m.group(1) if m else "?"
                    params = ""
                    if m:
                        depth = 0
                        k = m.end()
                        start = k
                        while k < len(hs):
                            if hs[k] == "(":
                                depth += 1
                            elif hs[k] == ")":
                                if depth == 0:
                                    params = hs[start:k]
                                    break
                                depth -= 1
                            k += 1
                    owner = ""
                    for ent in reversed(stack):
                        if ent[0] == "type":
                            mo = re.search(r"\b(?:class|struct|union|enum)\s+(?:class\s+|struct\s+)?(?:\[\[[^\]]*\]\]\s*)?([A-Za-z_]\w*)", ent[3])
                            owner = mo.group(1) if mo else ""
                            break
                    funcs.append((name, ln, line_at(i), params, owner))
            stmt_start = i + 1
        i += 1
    return funcs


def analyse(path, rel):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    lines_total = text.count("\n") + (0 if text.endswith("\n") or not text else 1)
    code, comment_lines = strip(text)
    clines = code.split("\n")
    blank = sum(1 for l in clines if not l.strip())
    code_lines = sum(1 for i, l in enumerate(clines) if l.strip())
    comment_only = sum(1 for i in comment_lines if i < len(clines) and not clines[i].strip())
    d = {
        "path": rel,
        "lines": lines_total,
        "code": code_lines,
        "comment_lines": len(comment_lines),
        "comment_only": comment_only,
        "blank": blank,
    }
    body = re.sub(r"^\s*#\s*include.*$", "", code, flags=re.M)
    body = re.sub(r"(?<![\w.])\d[\w.']*", " ", body)  # numeric literals (0x1F, 1.5f) are not identifiers
    idents = [m for m in RE_IDENT.findall(body) if m not in KEYWORDS and m not in ALIASES]
    d["idents"] = collections.Counter(idents)
    funcs = find_functions(code)
    d["funcs"] = [(nm, a, b, b - a + 1) for nm, a, b, _ in funcs]
    raw = text.split("\n")
    d["long120"] = sum(1 for l in raw if len(l) > 120)
    d["long160"] = sum(1 for l in raw if len(l) > 160)
    # packed lines: 2+ statements, or an if/for/while with its body on the same line
    d["packed"] = sum(1 for l in clines if (re.sub(r"for\s*\([^)]*\)", "", l).count(";") >= 2) or
                      re.search(r"^\s*(if|for|while)\s*\(.*\)\s*(return|break|continue|[A-Za-z_][\w.>\[\]-]*\s*=)[^;]*;\s*$", l))
    d["zd"] = sum(v for k, v in d["idents"].items() if k.startswith("zd_"))
    d["header_comment"] = any(i in comment_lines for i in range(0, 14))
    d["citations"] = len(re.findall(r"0x[0-9A-Fa-f]{5,8}\b", text))
    # a function is "commented" when a comment sits in its body or on the 4 lines above its first line
    d["uncommented"] = [(nm, a, ln) for nm, a, b, ln in d["funcs"]
                        if not any(i in comment_lines for i in range(max(a - 4, 0), b + 1))]
    params = []
    for _, _, _, ptxt in funcs:
        for part in re.split(r",(?![^<(]*[>)])", ptxt):
            m = re.findall(r"[A-Za-z_]\w*", part.split("=")[0])
            if len(m) >= 2 and m[-1] not in KEYWORDS:
                params.append(m[-1])
    d["params"] = params
    d["func_names"] = []
    for nm, *_ in funcs:
        q = nm.split("::")
        if len(q) >= 2 and q[-1].lstrip("~") == q[-2]:
            continue  # constructors and destructors carry the class's name
        d["func_names"].append(q[-1])
    d["types"] = RE_TYPE.findall(code)
    d["namespaces"] = [n for ns in RE_NS.findall(code) for n in ns.split("::")]
    d["macros"] = RE_MACRO.findall(text)
    d["includes"] = RE_INCLUDE.findall(text)
    # data members: identifiers ending in _ or starting m_
    d["members_underscore"] = {k for k in d["idents"] if re.fullmatch(r"[a-z]\w*_", k)}
    d["members_m"] = {k for k in d["idents"] if re.fullmatch(r"m_\w+", k)}
    d["constants_k"] = {k for k in d["idents"] if re.fullmatch(r"k[A-Z]\w*", k)}
    # local variables: "Type name =" / "Type name;" at statement start inside function bodies (approximate)
    locs = re.findall(r"(?m)^\s+(?:const\s+)?(?!(?:return|else|delete|goto|case|new|throw|using|namespace|typedef|public|"
                      r"private|protected|co_return)\b)(?:[A-Za-z_][\w:]*(?:<[^;>]*>)?[\s*&]+)([A-Za-z_]\w*)\s*(?:=|;|\{|\[)", body)
    d["locals"] = [l for l in locs if l not in KEYWORDS]
    return d


# Since wave 2c the top folders are PascalCase (`LyN/MotionLibrary`); the area tables below keep the old spellings
# (`lyn/mot`) so that the numbers of the waves compare, and this reads a path in the old spelling.
NEW_TO_OLD_MODULE = {"Actions": "act", "AiNative": "ai", "Animation": "ani", "BigFile": "big", "Bink": "bink",
                     "BootEnvironment": "boot_environment", "Camera": "cam", "CollisionObject": "cob", "CRuntime": "crt",
                     "Dynamics": "dyn", "EdgeAnimation": "edgeanim", "Events": "eve", "FIRe": "fire", "Input": "io", "K3D": "k3d",
                     "UserManager": "lyn", "MotionLibrary": "mot", "Motion": "motion", "Math": "mth", "NavigationModifier": "nav",
                     "Navigation": "navigation", "NodeNetwork": "net", "Objects": "obj", "Physics": "physics", "Pilot": "pilot",
                     "RenderParams": "rdp", "Reflection": "reflx", "Resource": "res", "SaveGame": "savegame", "Script": "scr",
                     "Skeleton": "skl", "Sound": "snd", "Strings": "str", "Tables": "tbl", "Time": "time", "Texts": "txt",
                     "Particles": "vfx", "World": "wor", "Zones": "zde"}


REAL_PATH = {}  # a path in the old spelling -> where the file is


def real_path(rel):
    return REAL_PATH.get(rel, os.path.join(SRC, rel))


def legacy_rel(rel):
    real = os.path.join(SRC, rel)
    parts = rel.split("/")
    parts[0] = parts[0].lower()
    if parts[0] == "lyn" and len(parts) > 1:
        parts[1] = NEW_TO_OLD_MODULE.get(parts[1], parts[1])
    REAL_PATH["/".join(parts)] = real
    return "/".join(parts)


def collect(legacy=False):
    """(path, path relative to engine/src); with legacy=True the relative path is in the old spelling the area tables use."""
    files = []
    for dp, dn, fn in os.walk(SRC):
        dn.sort()
        for f in sorted(fn):
            if f.endswith(EXTS):
                p = os.path.join(dp, f)
                files.append((p, legacy_rel(os.path.relpath(p, SRC)) if legacy else os.path.relpath(p, SRC)))
    return files


# The tree's top folders were gear/ lyn/ rabbids/ from wave 1 of the facelift (core/ engine/ gamecode/ before); the
# tables keep the old side names so numbers compare across the move, and the LyN modules their old system grouping
# (docs/engine.md, Layout).
SIDE_NAME = {"gear": "core", "lyn": "engine", "rabbids": "gamecode"}
SYSTEM_OF = {}
for _system, _modules in {"ai": "ai", "animation": "act ani edgeanim eve skl", "base": "boot_environment crt io lyn mth time",
                          "data": "big reflx res savegame txt", "graphics": "cam k3d rdp vfx",
                          "navigation": "nav navigation net pilot", "physics": "cob dyn mot motion physics zde",
                          "sound": "snd", "ui": "fire str", "video": "bink", "world": "obj scr tbl wor"}.items():
    for _m in _modules.split():
        SYSTEM_OF[_m] = _system


def side_of(rel):
    """The side of the engine/gamecode/abi/core/host rule a source path belongs to."""
    top = rel.split("/")[0]
    return SIDE_NAME.get(top, top)


def area_of(rel, deep):
    parts = rel.split("/")
    if parts[0] == "rabbids":
        if parts[1:2] == ["reflx"]:
            return "gamecode/reflx"
        if len(parts) == 2:
            return "gamecode/rabbids (root files)"
        return "gamecode/rabbids/" + parts[1]
    if parts[0] == "lyn" and len(parts) > 2:
        system = SYSTEM_OF.get(parts[1], "other")
        return "engine/" + system if not deep else "engine/%s/%s" % (system, parts[1] if len(parts) > 3 else "(root)")
    return SIDE_NAME.get(parts[0], parts[0]) if len(parts) > 1 else "(root)"


def pct(vals, p):
    if not vals:
        return 0
    s = sorted(vals)
    return s[min(len(s) - 1, int(round((len(s) - 1) * p)))]


def table(rows, header):
    out = ["| " + " | ".join(header) + " |", "|" + "|".join("---" for _ in header) + "|"]
    for r in rows:
        out.append("| " + " | ".join(str(x) for x in r) + " |")
    return "\n".join(out)


def resolve_includes(infos):
    """Map each file to the files it includes (module-relative include roots: any path suffix under src)."""
    by_suffix = collections.defaultdict(list)
    for rel in infos:
        parts = rel.split("/")
        for k in range(len(parts)):
            by_suffix["/".join(parts[k:])].append(rel)
    graph = {}
    for rel, d in infos.items():
        out = set()
        for inc in d["includes"]:
            cands = by_suffix.get(inc, [])
            if len(cands) == 1:
                out.add(cands[0])
            elif cands:
                near = [c for c in cands if os.path.dirname(c) == os.path.dirname(rel)]
                out.add(near[0] if near else sorted(cands)[0])
        graph[rel] = out
    return graph


def sccs(graph):
    index, low, onstack, stack, res, counter = {}, {}, set(), [], [], [0]
    sys.setrecursionlimit(100000)

    def visit(v):
        index[v] = low[v] = counter[0]
        counter[0] += 1
        stack.append(v)
        onstack.add(v)
        for w in graph.get(v, ()):
            if w not in graph:
                continue
            if w not in index:
                visit(w)
                low[v] = min(low[v], low[w])
            elif w in onstack:
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            comp = []
            while True:
                w = stack.pop()
                onstack.discard(w)
                comp.append(w)
                if w == v:
                    break
            res.append(comp)

    for v in graph:
        if v not in index:
            visit(v)
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--area", choices=["all", "gamecode", "engine"], default="all")
    ap.add_argument("--json")
    args = ap.parse_args()

    infos = {}
    for p, rel in collect(legacy=True):
        infos[rel] = analyse(p, rel)

    sel = {r: d for r, d in infos.items() if args.area == "all" or r.startswith(args.area + "/")}
    deep = args.area != "all"
    groups = collections.defaultdict(list)
    for r in sel:
        groups[area_of(r, deep)].append(r)

    report = {}
    out = []

    # 1 sizes
    rows = []
    for g in sorted(groups) + ["TOTAL"]:
        rels = groups[g] if g != "TOTAL" else list(sel)
        sizes = [sel[r]["lines"] for r in rels]
        small = sum(1 for s in sizes if s < 40)
        rows.append([g, len(rels), sum(sizes), int(statistics.median(sizes)), pct(sizes, 0.9), max(sizes), small,
                     "%d%%" % (100 * small // len(rels))])
        report["size:" + g] = rows[-1]
    out.append("### Files, lines and sizes\n")
    out.append(table(rows, ["area", "files", "lines", "median", "p90", "max", "files <40 lines", "share"]))

    # 2 comments
    rows = []
    for g in sorted(groups) + ["TOTAL"]:
        rels = groups[g] if g != "TOTAL" else list(sel)
        code = sum(sel[r]["code"] for r in rels)
        com = sum(sel[r]["comment_lines"] for r in rels)
        only = sum(sel[r]["comment_only"] for r in rels)
        nocom = sum(1 for r in rels if sel[r]["comment_lines"] == 0)
        nocom_big = sum(1 for r in rels if sel[r]["comment_lines"] == 0 and sel[r]["lines"] >= 100)
        rows.append([g, code, com, only, "%.2f" % (com / max(code, 1)), nocom, nocom_big])
    out.append("\n### Comments\n")
    out.append("(`comment lines` counts every line that carries a comment, `comment-only` the lines that are nothing else)\n")
    out.append(table(rows, ["area", "code lines", "comment lines", "comment-only", "comments per code line",
                            "files with no comment", "of them >=100 lines"]))

    rows = []
    for g in sorted(groups) + ["TOTAL"]:
        rels = groups[g] if g != "TOTAL" else list(sel)
        nf = sum(len(sel[r]["funcs"]) for r in rels)
        unc = sum(len(sel[r]["uncommented"]) for r in rels)
        unc30 = sum(1 for r in rels for _, _, ln in sel[r]["uncommented"] if ln >= 30)
        big30 = sum(1 for r in rels for _, _, _, ln in sel[r]["funcs"] if ln >= 30)
        nohdr = sum(1 for r in rels if not sel[r]["header_comment"])
        cites = sum(sel[r]["citations"] for r in rels)
        nocite = sum(1 for r in rels if sel[r]["citations"] == 0)
        rows.append([g, nf, "%d%%" % (100 * unc // max(nf, 1)), "%d of %d" % (unc30, big30), nohdr, cites, nocite])
    out.append("\n#### Explanations: functions without a comment, files without a header comment, address citations\n")
    out.append("(a function is uncommented when no comment is inside it or on the 4 lines above; a citation is any `0x` "
               "number of 5 to 8 hex digits)\n")
    out.append(table(rows, ["area", "functions", "uncommented", "uncommented of those >=30 lines", "files without a header "
                            "comment (first 14 lines)", "citations", "files with none"]))

    rows = []
    for g in sorted(groups) + ["TOTAL"]:
        rels = groups[g] if g != "TOTAL" else list(sel)
        code = sum(sel[r]["code"] for r in rels)
        l120 = sum(sel[r]["long120"] for r in rels)
        l160 = sum(sel[r]["long160"] for r in rels)
        pk = sum(sel[r]["packed"] for r in rels)
        zdn = sum(sel[r]["zd"] for r in rels)
        rows.append([g, "%.1f%%" % (100 * l120 / max(code, 1)), l160, "%.1f%%" % (100 * pk / max(code, 1)), zdn])
    out.append("\n#### Line shape: long lines, packed statements, `zd_` uses\n")
    out.append("(lines over 120 characters as a share of code lines; lines over 160; code lines holding two statements or an "
               "if/for/while with its one-statement body on the same line; uses of `zd_` identifiers)\n")
    out.append(table(rows, ["area", "lines >120", "lines >160", "packed lines", "zd_ uses"]))

    # 3 functions
    rows = []
    allf = []
    for g in sorted(groups):
        fl = []
        for r in groups[g]:
            for nm, a, b, ln in sel[r]["funcs"]:
                fl.append((ln, r, nm, a))
        allf += fl
        lens = [x[0] for x in fl]
        if lens:
            rows.append([g, len(lens), int(statistics.median(lens)), pct(lens, 0.9), max(lens),
                         sum(1 for x in lens if x > 100), sum(1 for x in lens if x > 300)])
    lens = [x[0] for x in allf]
    rows.append(["TOTAL", len(lens), int(statistics.median(lens)), pct(lens, 0.9), max(lens),
                 sum(1 for x in lens if x > 100), sum(1 for x in lens if x > 300)])
    out.append("\n### Function length (lines, heuristic finder)\n")
    out.append(table(rows, ["area", "functions", "median", "p90", "max", ">100 lines", ">300 lines"]))
    topall = sorted(allf, reverse=True)[:20]
    out.append("\n#### Longest 20 functions (whole selection)\n")
    out.append(table([[ln, "%s:%d" % (r, a), nm] for ln, r, nm, a in topall], ["lines", "where", "function"]))
    if args.area == "all":
        for top in ("gamecode", "engine", "host", "abi", "core"):
            sub = sorted(((ln, r, nm, a) for r in sel if side_of(r) == top
                          for nm, a, b, ln in sel[r]["funcs"]), reverse=True)[:20]
            out.append("\n#### Longest 20 functions in `%s`\n" % top)
            out.append(table([[ln, "%s:%d" % (r, a), nm] for ln, r, nm, a in sub], ["lines", "where", "function"]))

    # 4 identifiers
    out.append("\n### Identifier lengths and abbreviations (occurrences, comments and strings removed)\n")
    rows = []
    for g in sorted(groups) + ["TOTAL"]:
        rels = groups[g] if g != "TOTAL" else list(sel)
        c = collections.Counter()
        for r in rels:
            c.update(sel[r]["idents"])
        tot = sum(c.values())
        l1 = sum(v for k, v in c.items() if len(k) == 1)
        l2 = sum(v for k, v in c.items() if len(k) == 2)
        l3 = sum(v for k, v in c.items() if len(k) == 3)
        ab = sum(c[k] for k in ABBREVIATIONS)
        avg = sum(len(k) * v for k, v in c.items()) / max(tot, 1)
        rows.append([g, tot, "%.1f%%" % (100 * l1 / tot), "%.1f%%" % (100 * l2 / tot), "%.1f%%" % (100 * l3 / tot),
                     "%.1f%%" % (100 * ab / tot), "%.1f" % avg])
    out.append(table(rows, ["area", "identifier uses", "1 char", "2 chars", "3 chars", "listed abbreviations", "mean length"]))
    c = collections.Counter()
    for r in sel:
        c.update(sel[r]["idents"])
    out.append("\n#### The 40 commonest 1-3 character identifiers\n")
    short = [(k, v) for k, v in c.most_common() if len(k) <= 3 and k not in ("std", "f32", "i32", "u32", "u8", "u16",
                                                                           "i16", "i64", "u64", "f64", "zd")][:40]
    out.append(", ".join("`%s` %d" % kv for kv in short))
    abbr = [(k, c[k]) for k in ABBREVIATIONS if c[k]]
    abbr.sort(key=lambda kv: -kv[1])
    out.append("\n#### Listed abbreviations (uses)\n")
    out.append(", ".join("`%s` %d" % kv for kv in abbr))
    # parameters and locals
    pc = collections.Counter()
    lc = collections.Counter()
    for r in sel:
        pc.update(sel[r]["params"])
        lc.update(sel[r]["locals"])
    out.append("\n#### Parameters and locals (heuristic declarations)\n")
    rows = []
    for nm, cc in (("parameters", pc), ("locals", lc)):
        tot = sum(cc.values())
        rows.append([nm, tot, "%.0f%%" % (100 * sum(v for k, v in cc.items() if len(k) <= 3) / max(tot, 1)),
                     ", ".join("`%s` %d" % kv for kv in cc.most_common(15))])
    out.append(table(rows, ["kind", "declarations", "1-3 chars", "commonest"]))

    # 5 naming styles
    out.append("\n### Naming style mix (distinct names per category)\n")
    cats = collections.defaultdict(lambda: collections.defaultdict(set))
    for r, d in sel.items():
        for k in d["func_names"]:
            if k and k[0] != "~" and not k.startswith("operator"):
                cats["functions/methods (definitions)"][style(k)].add(k)
        for k in d["types"]:
            cats["types"][style(k)].add(k)
        for k in d["namespaces"]:
            cats["namespaces"][style(k)].add(k)
        for k in d["macros"]:
            cats["macros"][style(k)].add(k)
        for k in d["members_underscore"]:
            cats["members (trailing _)"][style(k)].add(k)
        for k in d["members_m"]:
            cats["members (m_ prefix)"][style(k)].add(k)
        for k in d["params"]:
            cats["parameters"][style(k)].add(k)
        for k in d["locals"]:
            cats["locals (heuristic)"][style(k)].add(k)
        base = os.path.splitext(os.path.basename(r))[0]
        cats["file names"][style(base)].add(r)
    dirs = set()
    for r in sel:
        parts = r.split("/")[:-1]
        for i in range(len(parts)):
            dirs.add("/".join(parts[: i + 1]))
    for dd in dirs:
        cats["folder names"][style(dd.split("/")[-1])].add(dd)
    rows = []
    for cat in cats:
        tot = sum(len(v) for v in cats[cat].values())
        mix = ", ".join("%s %d (%d%%)" % (s, len(v), 100 * len(v) // tot) for s, v in
                        sorted(cats[cat].items(), key=lambda kv: -len(kv[1])))
        rows.append([cat, tot, mix])
        report["style:" + cat] = {s: len(v) for s, v in cats[cat].items()}
    out.append(table(rows, ["category", "distinct", "style mix"]))
    # snake_case examples
    sn = collections.Counter()
    for r, d in sel.items():
        for k in d["idents"]:
            if style(k) == "snake_case" and k not in ("size_t",) and not k.endswith("_t"):
                sn[k] += d["idents"][k]
    longsn = [(k, v) for k, v in sn.most_common() if k.count("_") >= 2][:25]
    out.append("\n#### Long snake_case identifiers (2+ underscores), commonest\n")
    out.append(", ".join("`%s` %d" % kv for kv in longsn))
    # zd_ prefix usage
    zd = collections.Counter()
    for r, d in sel.items():
        for k, v in d["idents"].items():
            if k.startswith("zd_"):
                zd[k] += v
    out.append("\n`zd_` identifiers: %d distinct, %d uses.\n" % (len(zd), sum(zd.values())))

    # 6 headers and classes per file
    out.append("\n### Public headers and classes per file\n")
    hdr = sorted(((d["lines"], r) for r, d in sel.items() if r.endswith(".h")), reverse=True)
    hs = [x[0] for x in hdr]
    out.append("%d headers: median %d lines, p90 %d, max %d; %d headers over 500 lines.\n" %
               (len(hs), statistics.median(hs), pct(hs, 0.9), max(hs), sum(1 for x in hs if x > 500)))
    out.append(table([[l, r] for l, r in hdr[:12]], ["lines", "largest headers"]))
    multi = sorted(((len(d["types"]), r) for r, d in sel.items() if len(d["types"]) >= 4), reverse=True)
    cpf = [len(d["types"]) for d in sel.values()]
    out.append("\nType definitions (class/struct/enum/union with a body) per file: mean %.2f; files with 4 or more: %d "
               "of %d.\n" % (sum(cpf) / len(cpf), len(multi), len(sel)))
    out.append(table([[n, r] for n, r in multi[:12]], ["types", "files with the most type definitions"]))

    # 7 includes
    graph = resolve_includes(infos)
    comps = [c for c in sccs(graph) if len(c) > 1]
    out.append("\n### Includes\n")
    out.append("File-level include cycles (strongly connected sets of 2+ files): %d sets, %d files; the largest has %d.\n" %
               (len(comps), sum(len(c) for c in comps), max((len(c) for c in comps), default=0)))
    fgraph = collections.defaultdict(set)
    for a, outs in graph.items():
        da = os.path.dirname(a)
        for b in outs:
            db = os.path.dirname(b)
            if da != db:
                fgraph[da].add(db)
        fgraph.setdefault(da, set())
    fcomps = [c for c in sccs(dict(fgraph)) if len(c) > 1]
    out.append("Folder-level include cycles: %d sets; largest %d folders: %s\n" %
               (len(fcomps), max((len(c) for c in fcomps), default=0),
                ", ".join(sorted(max(fcomps, key=len))[:12]) if fcomps else "-"))
    bad = collections.Counter()
    ex = {}
    for r, outs in graph.items():
        side = side_of(r)
        sub = r.split("/")[1] if "/" in r else ""
        for b in outs:
            bs = side_of(b)
            if side == "gamecode" and bs not in ("gamecode", "abi", "core"):
                bad["gamecode -> " + bs] += 1
                ex.setdefault("gamecode -> " + bs, (r, b))
            if side == "abi" and bs not in ("abi", "core"):
                bad["abi -> " + bs] += 1
                ex.setdefault("abi -> " + bs, (r, b))
            if side == "engine" and bs == "gamecode":
                bad["engine -> gamecode"] += 1
                ex.setdefault("engine -> gamecode", (r, b))
            if side in ("engine", "gamecode", "abi", "core") and bs == "host":
                bad[side + " -> host"] += 1
                ex.setdefault(side + " -> host", (r, b))
            if side == "core" and bs not in ("core",):
                bad["core -> " + bs] += 1
                ex.setdefault("core -> " + bs, (r, b))
    out.append("Boundary breaks (an include crossing the engine / gamecode / abi / core / host rule): %s\n" %
               (", ".join("%s: %d (e.g. %s -> %s)" % ((k, v) + ex[k]) for k, v in bad.items()) or "none"))
    # most included headers
    fan = collections.Counter()
    for outs in graph.values():
        for b in outs:
            fan[b] += 1
    out.append("\nMost included files: " + ", ".join("`%s` %d" % kv for kv in fan.most_common(8)) + "\n")

    print("\n".join(out))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(report, f, indent=1, default=list)


if __name__ == "__main__":
    main()
