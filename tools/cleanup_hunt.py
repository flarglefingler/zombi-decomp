#!/usr/bin/env python3
"""The deep hunt for readability problems (docs/after-finishing/cleanup-plan.md, sections 1.2 and 1.3).

Counts, per area of engine/src, the leftovers of a literal decompile and the other things that make code hard to
read, and measures how deeply the project's own tools are woven into the game's code:

  * hex numbers in code, Ghidra-style names, goto, switch, deep nesting, unrolled runs
  * near-duplicated code (a crude hash of 8 normalised lines)
  * functions nothing calls, functions only the tools call
  * C-style casts, raw new/delete, globals, function-local statics, error-handling styles, TODO-style notes
  * float / f32 / double and int / i32 mixes, string literals, getters without const
  * tool entanglement: ZD_* environment reads, tool-only comments and hooks in production code

    tools/cleanup_hunt.py            everything
    tools/cleanup_hunt.py --section clones|dead|tools|style

Heuristics on tokens, not a compiler: good to a few percent, meant for before/after comparison. Read-only.
"""
import argparse
import collections
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_measure as cm  # noqa: E402

ROOT = cm.ROOT
TRIVIAL = re.compile(r"^(\{|\}|\};|\}\)?;?|else|else \{|\} else \{|break;|return;|continue;|default:|public:|private:|protected:)$")
GHIDRA = re.compile(r"\b(FUN_[0-9A-Fa-f]{6,8}|DAT_[0-9A-Fa-f]{6,8}|PTR_[0-9A-Za-z_]+|param_\d+|local_[0-9a-f]+(?:_\d+)?|"
                    r"[ufbsipc]Var\d+|p[uif]Var\d+|in_[A-Z]{2,3}\w*|unaff_\w+|extraout_\w+|iVar\d+|uVar\d+)\b")
HEX = re.compile(r"\b0x[0-9A-Fa-f]+[uUlL]*\b")
CCAST = re.compile(r"\((?:u8|u16|u32|u64|i8|i16|i32|i64|f32|f64|int|float|double|char|short|long|unsigned(?: int| char| long)?|"
                   r"size_t|void\s*\*|const char\s*\*|[A-Za-z_]\w*(?:::\w+)*\s*\*+)\)\s*[A-Za-z_(&*0-9\-~!]")
NOTE = re.compile(r"\b(TODO|FIXME|XXX|HACK)\b|stand-in|stand in|placeholder|not traced|untraced|unknown")


def files():
    out = {}
    for p, rel in cm.collect():
        text = open(p, encoding="utf-8", errors="replace").read()
        code, comments = cm.strip(text)
        raw = text.split("\n")
        com_text = []
        for i in sorted(comments):
            if i < len(raw):
                com_text.append(raw[i])
        out[rel] = {"text": text, "code": code, "clines": code.split("\n"), "comment_lines": comments, "raw": raw,
                    "comment_text": "\n".join(com_text)}
    return out


def area(rel):
    return cm.area_of(rel, False)


def short_area(rel):
    p = rel.split("/")
    if p[0] == "gamecode" and len(p) > 2 and p[1] == "rabbids":
        return "gamecode"
    return p[0] if p[0] != "engine" else "engine"


def table(rows, header):
    return cm.table(rows, header)


def literal_leftovers(fs, groups):
    out = ["### Literal-decompile leftovers\n"]
    rows = []
    for g in sorted(groups):
        c = collections.Counter()
        for r in groups[g]:
            f = fs[r]
            code = f["code"]
            lines = f["clines"]
            decl = re.compile(r"constexpr|\benum\b|#\s*define|\bconst\b.*=|\bk[A-Z]\w*\s*=|^\s*case\b|\bstatic\b.*=")
            for ln in lines:
                hx = HEX.findall(ln)
                if not hx:
                    continue
                c["hexlines"] += 1
                c["hex"] += len(hx)
                if not decl.search(ln):
                    c["hex_unnamed"] += len(hx)
                c["hex_big"] += sum(1 for h in hx if len(h.rstrip("uUlL")) - 2 >= 5)
            c["ghidra_code"] += len(GHIDRA.findall(code))
            c["ghidra_comment"] += len(GHIDRA.findall(f["comment_text"]))
            c["goto"] += len(re.findall(r"\bgoto\b", code))
            c["switch"] += len(re.findall(r"\bswitch\s*\(", code))
            c["offset_comments"] += len(re.findall(r"\+0x[0-9A-Fa-f]+", f["comment_text"]))
            c["float_lit_odd"] += len(re.findall(r"\b\d+\.\d{6,}f?\b", code))
        rows.append([g, c["hex"], c["hex_unnamed"], c["hex_big"], c["ghidra_code"], c["ghidra_comment"], c["goto"],
                     c["switch"], c["offset_comments"], c["float_lit_odd"]])
    tot = [sum(r[i] for r in rows) for i in range(1, 10)]
    rows.append(["TOTAL"] + tot)
    out.append(table(rows, ["area", "hex literals in code", "...outside a named constant/case/enum", "...of 5+ digits "
                            "(addresses, hashes)", "Ghidra names in code", "Ghidra names in comments", "goto", "switch",
                            "`+0x` offsets in comments", "floats with 6+ decimals"]))
    # functions: nesting, cases, unrolled runs
    out.append("\n#### Functions: deep nesting, large switches, unrolled runs\n")
    rows = []
    worst_nest = []
    worst_case = []
    for g in sorted(groups):
        nest = bigcase = runs = runlines = 0
        for r in groups[g]:
            f = fs[r]
            lines = f["clines"]
            for nm, a, b, ln in cm.find_functions(f["code"]) and [(x[0], x[1], x[2], x[2] - x[1] + 1) for x in cm.find_functions(f["code"])]:
                seg = lines[a:b + 1]
                if not seg:
                    continue
                base = len(seg[0]) - len(seg[0].lstrip(" "))
                depth = max(((len(l) - len(l.lstrip(" "))) - base) // 4 for l in seg if l.strip()) if seg else 0
                cases = sum(1 for l in seg if re.match(r"\s*(case\b|default\s*:)", l))
                if depth >= 6:
                    nest += 1
                    worst_nest.append((depth, r, a, nm))
                if cases >= 25:
                    bigcase += 1
                    worst_case.append((cases, r, a, nm))
            # unrolled: 4+ consecutive lines equal once digits are masked
            prev = None
            run = 0
            for l in lines + [""]:
                k = re.sub(r"\d+", "#", l.strip())
                if k and k == prev and len(k) > 12 and not TRIVIAL.match(k):
                    run += 1
                else:
                    if run >= 3:
                        runs += 1
                        runlines += run + 1
                    run = 0
                prev = k
        rows.append([g, nest, bigcase, runs, runlines])
    out.append(table(rows, ["area", "functions nested 6+ levels", "functions with 25+ case labels",
                            "unrolled runs (4+ lines alike)", "lines in them"]))
    out.append("\nDeepest nesting: " + ", ".join("%d levels `%s:%d` %s" % (d, r, a, n) for d, r, a, n in
                                                 sorted(worst_nest, reverse=True)[:6]))
    out.append("\n\nLargest switches: " + ", ".join("%d cases `%s:%d` %s" % (d, r, a, n) for d, r, a, n in
                                                    sorted(worst_case, reverse=True)[:6]) + "\n")
    return out


def clones(fs, groups):
    out = ["### Duplicated code (crude clone hash: 8 consecutive normalised lines)\n"]
    W = 8
    keep = {}
    wins = collections.defaultdict(list)
    for r, f in fs.items():
        seq = []
        for i, l in enumerate(f["clines"]):
            s = l.strip()
            if len(s) < 4 or TRIVIAL.match(s) or s.startswith("#"):
                continue
            seq.append((i, s))
        keep[r] = seq
        for j in range(len(seq) - W + 1):
            exact = " ".join(x[1] for x in seq[j:j + W])
            h = hashlib.md5(re.sub(r"[A-Za-z_]\w*", "I", re.sub(r"\b\d[\w.]*", "N", exact)).encode()).hexdigest()
            wins[h].append((r, j))
    exact_cnt = collections.defaultdict(list)
    covered = collections.defaultdict(set)
    pairs = collections.Counter()
    for h, locs in wins.items():
        if len(locs) < 2:
            continue
        # skip tables of the same shape inside one file only when they are the only occurrences
        for r, j in locs:
            for k in range(j, j + W):
                covered[r].add(keep[r][k][0])
        files_ = sorted({r for r, _ in locs})
        if len(files_) >= 2:
            for a in range(len(files_)):
                for b in range(a + 1, min(len(files_), a + 6)):
                    pairs[(files_[a], files_[b])] += 1
    rows = []
    tot_c = tot_l = 0
    for g in sorted(groups):
        code = sum(1 for r in groups[g] for l in fs[r]["clines"] if l.strip())
        cov = sum(len(covered[r]) for r in groups[g])
        tot_c += cov
        tot_l += code
        rows.append([g, code, cov, "%.1f%%" % (100 * cov / max(code, 1))])
    rows.append(["TOTAL", tot_l, tot_c, "%.1f%%" % (100 * tot_c / max(tot_l, 1))])
    out.append("(a line is covered when it sits in an 8-line window whose identifiers-and-numbers-masked text occurs "
               "somewhere else, or twice in the same place: type-2 clones; table-like registrations inflate it)\n")
    out.append(table(rows, ["area", "code lines", "lines in a repeated window", "share"]))
    out.append("\n#### File pairs sharing the most repeated windows\n")
    out.append(table([[n, a, b] for (a, b), n in pairs.most_common(15)], ["windows", "file", "file"]))
    return out


def dead_code(fs, groups):
    out = ["### Functions nothing calls, and functions only the tools call\n"]
    infos = {}
    occ = collections.Counter()
    occ_prod = collections.Counter()
    defs = collections.defaultdict(list)
    for r, f in fs.items():
        d = cm.analyse(os.path.join(cm.SRC, r), r)
        infos[r] = d
        occ.update(d["idents"])
        if not r.startswith("host/"):
            occ_prod.update(d["idents"])
        for nm, a, b, ln in d["funcs"]:
            base = nm.split("::")[-1]
            q = nm.split("::")
            if len(q) >= 2 and q[-1].lstrip("~") == q[-2]:
                continue
            if base in ("main", "operator") or base.startswith("operator") or base.startswith("~"):
                continue
            defs[base].append((r, a + 1, ln))
    unused = []
    toolonly = []
    for n, ds in defs.items():
        nd = len(ds)
        is_head_decl = any(not r.endswith((".cpp", ".mm")) for r, _, _ in ds)
        allowed = nd + (0 if is_head_decl else 1)  # the definition(s) plus one declaration in a header
        if occ[n] <= allowed:
            unused.append((n, ds))
        elif not any(r.startswith("host/") for r, _, _ in ds) and occ_prod[n] <= allowed and occ[n] > allowed:
            toolonly.append((n, ds))
    rows = []
    cu = collections.Counter()
    ct = collections.Counter()
    lu = collections.Counter()
    for n, ds in unused:
        g = short_area(ds[0][0])
        cu[g] += 1
        lu[g] += sum(x[2] for x in ds)
    for n, ds in toolonly:
        ct[short_area(ds[0][0])] += 1
    for g in ("engine", "gamecode", "abi", "core", "host"):
        rows.append([g, cu[g], lu[g], ct[g]])
    out.append(table(rows, ["area", "defined, no other mention anywhere (candidates)", "their lines",
                            "defined in production code, mentioned only by host/ tools"]))
    out.append("\nCandidates are by name, so a virtual override or a callback table entry may be a false positive; "
               "sample of the unused ones:\n")
    big = sorted(((sum(x[2] for x in ds), n, ds[0][0], ds[0][1]) for n, ds in unused), reverse=True)[:12]
    out.append(table([[ln, "%s:%d" % (r, a), n] for ln, n, r, a in big], ["lines", "where", "function"]))
    smp = sorted(((n, ds[0][0], ds[0][1]) for n, ds in toolonly if not n.startswith("zd_") or True))[:0]
    tbig = sorted(((sum(x[2] for x in ds), n, ds[0][0], ds[0][1]) for n, ds in toolonly), reverse=True)[:12]
    out.append("\nProduction functions only the tools mention (the tool-only getters and hooks):\n")
    out.append(table([[ln, "%s:%d" % (r, a), n] for ln, n, r, a in tbig], ["lines", "where", "function"]))
    # files in tree but not in CMake
    cm_text = ""
    for dp, dn, fn in os.walk(os.path.join(ROOT, "engine")):
        dn[:] = [x for x in dn if x != "build"]
        for f in fn:
            if f == "CMakeLists.txt" or f.endswith(".cmake"):
                cm_text += open(os.path.join(dp, f), errors="replace").read()
    missing = [r for r in fs if r.endswith((".cpp", ".mm")) and ("src/" + r) not in cm_text and os.path.basename(r) not in cm_text]
    out.append("\n.cpp/.mm files not named in any CMake file: %d %s\n" % (len(missing), missing[:8]))
    return out


def style_counts(fs, groups):
    out = ["### Language-level habits\n"]
    rows = []
    for g in sorted(groups):
        c = collections.Counter()
        for r in groups[g]:
            f = fs[r]
            code = f["code"]
            c["ccast"] += len(CCAST.findall(code))
            c["new"] += len(re.findall(r"\bnew\s+[A-Za-z_]", code))
            c["delete"] += len(re.findall(r"\bdelete\b(?!\s*;)(?!\s*\w+\s*\()", code))
            c["malloc"] += len(re.findall(r"\b(malloc|calloc|free|realloc)\s*\(", code))
            c["reinterpret"] += len(re.findall(r"\breinterpret_cast\b", code))
            c["const_cast"] += len(re.findall(r"\bconst_cast\b", code))
            c["globals"] += len(re.findall(r"(?m)^(?:extern\s+|static\s+)?(?!return)[\w:<>,\*& ]+\s+\*?g_\w+\s*(?:=|;|\{)", code))
            c["static_local"] += len(re.findall(r"(?m)^\s{4,}static\s+(?!constexpr|const\b|inline)", code))
            c["static_ns"] += len(re.findall(r"(?m)^static\s+(?!constexpr|const\b|inline|void|bool|f32|i32|u32|float|int)[\w:<>]+\s+\w+\s*(?:=|;|\{)", code))
            c["throw"] += len(re.findall(r"\bthrow\b", code))
            c["catch"] += len(re.findall(r"\bcatch\s*\(", code))
            c["fatal"] += len(re.findall(r"\bfatal\w*\s*\(", code))
            c["assert"] += len(re.findall(r"\bassert\s*\(", code))
            c["abort"] += len(re.findall(r"\b(abort|exit|_exit|quick_exit)\s*\(", code))
            c["optional"] += len(re.findall(r"std::optional", code))
            c["printf"] += len(re.findall(r"\b(?:std::)?f?printf\s*\(|std::cerr|std::cout", code))
            c["notes"] += len(NOTE.findall(f["comment_text"]))
            c["I"] += f["comment_text"].count("[I]")
            c["V"] += f["comment_text"].count("[V]")
            c["float"] += len(re.findall(r"\bfloat\b", code))
            c["f32"] += len(re.findall(r"\bf32\b", code))
            c["double"] += len(re.findall(r"\bdouble\b", code))
            c["int"] += len(re.findall(r"\bint\b", code))
            c["i32"] += len(re.findall(r"\bi32\b", code))
            c["unsigned"] += len(re.findall(r"\bunsigned\b", code))
            c["u32"] += len(re.findall(r"\bu32\b", code))
            c["strings"] += len(re.findall(r'"[^"\n]+"', f["text"])) if False else sum(1 for _ in re.finditer(r'""', code))
        rows.append([g, c["ccast"], c["new"] + c["delete"] + c["malloc"], c["reinterpret"], c["globals"],
                     c["static_local"], c["throw"], c["fatal"] + c["abort"], c["assert"], c["printf"], c["notes"],
                     c["I"], c["V"], "%d/%d/%d" % (c["float"], c["f32"], c["double"]),
                     "%d/%d" % (c["int"], c["i32"]), "%d/%d" % (c["unsigned"], c["u32"])])
    tot = []
    for i in range(1, 13):
        tot.append(sum(r[i] for r in rows))
    for i in (13, 14, 15):
        parts = [sum(int(r[i].split("/")[k]) for r in rows) for k in range(len(rows[0][i].split("/")))]
        tot.append("/".join(map(str, parts)))
    rows.append(["TOTAL"] + tot)
    out.append(table(rows, ["area", "C-style casts", "new/delete/malloc", "reinterpret_cast", "`g_` globals",
                            "function-local statics", "throw", "fatal/abort/exit", "assert", "printf/cout", "TODO/stand-in/"
                            "unknown notes", "[I] marks", "[V] marks", "float/f32/double", "int/i32", "unsigned/u32"]))
    # magic strings
    lit = collections.Counter()
    for r, f in fs.items():
        if r.startswith("host/"):
            continue
        for m in re.finditer(r'"((?:\\.|[^"\\\n]){3,})"', f["text"]):
            lit[m.group(1)] += 1
    rep = [(n, s) for s, n in lit.most_common(400) if n >= 5 and not s.startswith(("m_", "rabbids::")) and "/" not in s][:12]
    out.append("\nString literals repeated 5+ times in production code (not field names): " +
               ", ".join("`%s` x%d" % (s[:30], n) for n, s in rep) + "\n")
    fieldlits = sum(n for s, n in lit.items() if s.startswith("m_"))
    out.append("Reflected-field name literals (`\"m_...\"`) in production code: %d uses, %d distinct.\n" %
               (fieldlits, sum(1 for s in lit if s.startswith("m_"))))
    # getters without const
    nc = tot_get = 0
    for r, f in fs.items():
        if not r.endswith(".h"):
            continue
        for m in re.finditer(r"(?m)^\s+(?!return|virtual|static|using|typedef|explicit)([\w:<>,\*& ]+?)\s+([a-z]\w*)\(\)\s*(const)?\s*(?:override)?\s*(\{|;)", f["code"]):
            if m.group(1).strip() in ("void", "bool ") or m.group(1).strip().startswith(("void", "~")):
                continue
            tot_get += 1
            if not m.group(3):
                nc += 1
    out.append("No-argument non-void member functions declared in headers: %d, of which not `const`: %d (%.0f%%).\n" %
               (tot_get, nc, 100 * nc / max(tot_get, 1)))
    byval = sum(len(re.findall(r"\((?:[^()]*,\s*)?(?:const\s+)?std::(?:string|vector<[^()]*>|map<[^()]*>)\s+\w+\s*[,)]", f["code"]))
                for f in fs.values())
    out.append("Parameters taking a std::string / vector / map by value: %d.\n" % byval)
    return out


def entanglement(fs):
    out = ["### Tool entanglement: how far our own tools reach into the game's code\n"]
    envs = collections.defaultdict(collections.Counter)
    envfiles = collections.defaultdict(set)
    for r, f in fs.items():
        a = short_area(r)
        for m in re.finditer(r'"(ZD_[A-Z0-9_]+)', f["text"]):
            envs[a][m.group(1)] += 1
            envfiles[a].add(r)
        if re.search(r"getenv\(", f["code"]):
            envs[a]["(getenv)"] += len(re.findall(r"getenv\(", f["code"]))
            envfiles[a].add(r)
    rows = []
    for a in ("abi", "core", "engine", "gamecode", "host"):
        rows.append([a, sum(envs[a].values()), len([k for k in envs[a] if k.startswith("ZD_")]), len(envfiles[a])])
    out.append(table(rows, ["area", "ZD_*/getenv mentions", "distinct ZD_ variables", "files reading them"]))
    prod_env = sorted({k for a in ("core", "engine", "gamecode") for k in envs[a] if k.startswith("ZD_")})
    out.append("\nDistinct ZD_ variables read by production code (core, engine, gamecode): %d.\n" % len(prod_env))
    # tool-hook comments
    pat = re.compile(r"\b(tools? only|tools-only|only for the tools|for the tools|the tools'|test hook|for tests?\b|test-only|"
                     r"diagnostic|debug hook|census|headless|probe\b|regress|fixture|dump(?:s|ed)?\b|zd_Test|--[a-z][a-z-]+)", re.I)
    rows = []
    worst = []
    for a in ("abi", "core", "engine", "gamecode"):
        n = 0
        fl = 0
        for r, f in fs.items():
            if short_area(r) != a:
                continue
            k = len(pat.findall(f["comment_text"]))
            if k:
                fl += 1
                n += k
                worst.append((k, r))
        rows.append([a, n, fl])
    out.append("\nComments that talk about tools, tests, dumps, probes, census or command-line options, in production code:\n")
    out.append(table(rows, ["area", "mentions", "files"]))
    out.append("\nFiles with the most: " + ", ".join("`%s` %d" % (r, k) for k, r in sorted(worst, reverse=True)[:8]) + "\n")
    # tool-named symbols in production code
    syms = collections.Counter()
    for r, f in fs.items():
        if short_area(r) in ("engine", "gamecode", "abi", "core"):
            for m in re.finditer(r"\b(zd_\w*(?:Test|Probe|Census|Dump|Check|Debug|Trace|Hook)\w*|\w*(?:Census|Probe|Dump|Debug|Trace)\w*)\s*\(", f["code"]):
                syms[m.group(1)] += 1
    out.append("\nDiagnostic-named calls/definitions in production code: %d distinct, %d uses; commonest: %s\n" %
               (len(syms), sum(syms.values()), ", ".join("`%s` %d" % kv for kv in syms.most_common(10))))
    th = fs.get("abi/tools.h")
    if th:
        out.append("`abi/tools.h`: %d lines, %d type definitions (the gamecode's export for the tools; every class a tool "
                   "inspects has an entry).\n" % (len(th["raw"]), len(re.findall(r"\b(?:struct|class)\s+\w+\s*\{", th["code"]))))
    t = fs.get("gamecode/rabbids/tools.cpp")
    if t:
        out.append("`gamecode/rabbids/tools.cpp`: %d lines, %d includes of game classes.\n" %
                   (len(t["raw"]), len(re.findall(r'#\s*include\s*"rabbids/', t["text"]))))
    hostn = sum(1 for r in fs if r.startswith("host/tools/"))
    hostl = sum(len(f["raw"]) for r, f in fs.items() if r.startswith("host/tools/"))
    allp = sum(len(f["raw"]) for r, f in fs.items() if not r.startswith("host/"))
    out.append("`host/tools/`: %d files, %d lines (%.0f%% of the size of engine + gamecode + abi + core).\n" %
               (hostn, hostl, 100 * hostl / max(allp, 1)))
    # python tools
    tdir = os.path.join(ROOT, "tools")
    py = [f for f in os.listdir(tdir) if f.endswith(".py")]
    c = collections.Counter()
    for f in py:
        t = open(os.path.join(tdir, f), errors="replace").read()
        c["scripts"] += 1
        if "subprocess" in t or "ZOMBI" in t:
            c["run the app"] += 1
        if "engine/src" in t:
            c["name source paths"] += 1
        if re.search(r"\bre\.(search|match|findall|finditer|compile)\b", t) and ("ZOMBI" in t or "subprocess" in t):
            c["parse the app's output with regexes"] += 1
        if "docs/" in t:
            c["name doc paths"] += 1
    out.append("\n`tools/*.py` (%s): %s.\n" % (c["scripts"], ", ".join("%d %s" % (v, k) for k, v in c.items() if k != "scripts")))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--section", choices=["all", "leftovers", "clones", "dead", "style", "tools"], default="all")
    args = ap.parse_args()
    fs = files()
    groups = collections.defaultdict(list)
    for r in fs:
        groups[area(r)].append(r)
    out = []
    want = lambda s: args.section in ("all", s)
    if want("leftovers"):
        out += literal_leftovers(fs, groups)
    if want("style"):
        out += style_counts(fs, groups)
    if want("clones"):
        out += clones(fs, groups)
    if want("dead"):
        out += dead_code(fs, groups)
    if want("tools"):
        out += entanglement(fs)
    print("\n".join(out))


if __name__ == "__main__":
    main()
