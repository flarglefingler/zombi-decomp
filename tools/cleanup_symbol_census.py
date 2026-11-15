#!/usr/bin/env python3
"""A census of the names declared in engine/src: the seed of the facelift's rename map.

One row per declared symbol (namespace, type, function or method definition, data member, constant, macro, file,
folder) with where it is, its naming style, its length, and the best known ORIGINAL name for it and where that name
comes from. The rename map of docs/after-finishing/cleanup-plan.md (section 4) starts from this CSV: a reviewer fills the
`new_name` and `reason` columns, nothing is applied without a reviewed row.

    tools/cleanup_symbol_census.py --summary                 counts per kind, style, prefix and original-name source
    tools/cleanup_symbol_census.py --csv rename_map.csv      the rows (old name, kind, file, line, style, source, ...)
    tools/cleanup_symbol_census.py --dll-strings FILE        also mark types found in `strings` output of the gamecode DLL
    tools/cleanup_symbol_census.py --lyn-names FILE          also mark names found in a list of LyN names (one per line)

Original-name sources it can see by itself:
  reflected-comment   a data member declared with a `// +0xNN m_Name` comment: m_Name is the game's field name
  field-literal       a reflection string literal "m_Name" next to the declaration
  abi-map             a function whose name is a row of data/abi_map.csv (the AI function table)
  dll-string          a type whose name is a `rabbids::`/`sharedLib::` name in the DLL's strings (--dll-strings)
  lyn-list            a name in the LyN name list (--lyn-names): the Wii U vtables, the JD4 symbols (names only)
  address             the symbol's comment cites a DLL/exe address: a function the original has, unnamed there
  none                nothing known: invented by us (should carry a provenance note after the facelift)

Heuristic (token level, no compiler): the real rename uses clang's AST; this census is for the map's first draft and
for the before/after numbers. Read-only.
"""
import argparse
import collections
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_measure as cm  # noqa: E402

ROOT = cm.ROOT
RE_MEMBER_DECL = re.compile(r"^\s+(?!return|using|typedef|friend|static_assert|case|else|delete|throw)(?:[\w:<>,\*&\s\[\]]+?)[\s\*&]"
                            r"([a-z][A-Za-z0-9]*_|m_[A-Za-z0-9_]+)\s*(?:=|;|\{|\[)")
RE_CONST = re.compile(r"\b(?:static\s+)?constexpr\s+[\w:<>,\*&\s]+?\s+(k[A-Z]\w*)\s*(?:=|\{|\[)")
RE_ENUMVAL = re.compile(r"enum\s+(class\s+|struct\s+)?(\w+)[^;{]*\{([^}]*)\}", re.S)
RE_NSDECL = re.compile(r"\bnamespace\s+([A-Za-z_][\w:]*)\s*\{")
RE_REFL = re.compile(r"\bm_[A-Za-z0-9_]+")


def load_set(path, pattern=None):
    s = set()
    if path:
        for line in open(path, errors="replace"):
            line = line.strip()
            if pattern:
                for m in re.finditer(pattern, line):
                    s.add(m.group(0))
            elif line:
                s.add(line)
    return s


def build_rows(dll=(), lyn=()):
    """The census rows (a list of dicts). `dll` is a set of `rabbids::Name` strings from the DLL, `lyn` a set of
    lower-cased LyN names; both may be empty. Also used by tools/cleanup_names.py."""
    dll_parts = {p for n in dll for p in n.split("::")[1:]}
    abi = set()
    amap = os.path.join(ROOT, "data", "abi_map.csv")
    if os.path.exists(amap):
        for line in open(amap).read().split("\n")[1:]:
            if line:
                abi.add(line.split(",")[1])

    rows = []

    def add(kind, name, qual, rel, line, source="none", original="", scoped=""):
        base = name
        zd = base.startswith("zd_")
        rows.append({"kind": kind, "old_name": qual, "name": name, "file": "engine/src/" + rel, "line": line,
                     "style": cm.style(name), "length": len(name), "zd_prefix": int(zd),
                     "original_name": original, "original_source": source, "new_name": "", "reason": "",
                     "scoped": scoped})

    dirs = set()
    seen_ns = set()
    for p, rel in cm.collect():
        text = open(p, encoding="utf-8", errors="replace").read()
        code, comment_lines = cm.strip(text)
        raw = text.split("\n")
        parts = rel.split("/")
        for i in range(len(parts) - 1):
            dirs.add("/".join(parts[: i + 1]))
        base = os.path.splitext(parts[-1])[0]
        add("file", parts[-1], rel, rel, 1)
        nsl = RE_NSDECL.findall(code)
        ns = nsl[0] if nsl else ""
        for n in sorted(set(nsl)):
            if n not in seen_ns:
                seen_ns.add(n)
                add("namespace", n.split("::")[-1], n, rel, 1)
        # types
        for m in cm.RE_TYPE.finditer(code):
            nm = m.group(1)
            line = code.count("\n", 0, m.start()) + 1
            src, orig = "none", ""
            if nm in dll_parts:
                src, orig = "dll-string", nm
            elif nm.lower() in lyn:
                src, orig = "lyn-list", nm
            add("type", nm, (ns + "::" if ns else "") + nm, rel, line, src, orig)
        # functions
        for nm, a, b, params, owner in cm.find_functions_ex(code):
            q = nm.split("::")
            fn = q[-1]
            if fn.startswith("operator") or fn == "?" or fn.startswith("~"):
                continue
            cls = q[-2] if len(q) >= 2 else owner
            if cls and fn == cls:
                continue  # constructor
            qual = (ns + "::" if ns else "") + ((cls + "::") if cls else "") + fn
            src, orig = "none", ""
            if fn in abi:
                src, orig = "abi-map", fn
            elif re.search(r"0x[0-9A-Fa-f]{5,8}", " ".join(raw[max(a - 4, 0):a + 2])):
                src = "address"
            elif fn.lower() in lyn and len(fn) > 8 and any(c.isupper() for c in fn[1:]):  # a generic word is no evidence
                src, orig = "lyn-list", fn
            add("function", fn, qual, rel, a + 1, src, orig)
        # data members, with their reflected names
        if rel.endswith((".h", ".hpp")):
            for i, l in enumerate(code.split("\n")):
                m = RE_MEMBER_DECL.match(l)
                if m:
                    nm = m.group(1)
                    cm_text = raw[i] if i < len(raw) else ""
                    mm = RE_REFL.search(cm_text.split("//", 1)[1]) if "//" in cm_text else None
                    if mm is None and i > 0 and raw[i - 1].lstrip().startswith("//") and "+0x" in raw[i - 1]:  # the comment above (wave 1b moves long trailing ones there)
                        mm = RE_REFL.search(raw[i - 1].split("//", 1)[1])
                    src, orig = ("reflected-comment", mm.group(0)) if mm else ("none", "")
                    add("member", nm, nm, rel, i + 1, src, orig)
                for c in RE_CONST.findall(l):
                    add("constant", c, c, rel, i + 1)
        else:
            for i, l in enumerate(code.split("\n")):
                for c in RE_CONST.findall(l):
                    add("constant", c, c, rel, i + 1)
        for mm in cm.RE_MACRO.finditer(text):
            add("macro", mm.group(1), mm.group(1), rel, text.count("\n", 0, mm.start()) + 1)
        for e in RE_ENUMVAL.finditer(code):
            for v in e.group(3).split(","):
                v = v.split("=")[0].strip()
                if re.fullmatch(r"[A-Za-z_]\w*", v):
                    add("enumerator", v, e.group(2) + "::" + v, rel, code.count("\n", 0, e.start()) + 1,
                        scoped="enum class" if e.group(1) else "enum")
    for d in sorted(dirs):
        add("folder", d.split("/")[-1], d, d + "/", 0)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--csv")
    ap.add_argument("--summary", action="store_true")
    ap.add_argument("--dll-strings")
    ap.add_argument("--lyn-names")
    args = ap.parse_args()

    dll = load_set(args.dll_strings, r"(?:rabbids|rabbids_save|sharedLib|Crabbids)::[A-Za-z0-9_:]+")
    lyn = {x.lower() for x in load_set(args.lyn_names)}
    rows = build_rows(dll, lyn)

    if args.csv:
        with open(args.csv, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
        print("wrote %d rows to %s" % (len(rows), args.csv))
    if args.summary or not args.csv:
        by = collections.Counter(r["kind"] for r in rows)
        print("| kind | symbols | with zd_ | 1-3 chars | snake_case | original name known |")
        print("|---|---|---|---|---|---|")
        for k, n in by.most_common():
            rs = [r for r in rows if r["kind"] == k]
            print("| %s | %d | %d | %d | %d | %d |" % (k, n, sum(r["zd_prefix"] for r in rs),
                  sum(1 for r in rs if r["length"] <= 3), sum(1 for r in rs if "snake" in r["style"]),
                  sum(1 for r in rs if r["original_name"])))
        print("\n| original-name source | symbols |\n|---|---|")
        for k, n in collections.Counter(r["original_source"] for r in rows).most_common():
            print("| %s | %d |" % (k, n))
        print("\n| kind | style mix |\n|---|---|")
        for k in ("type", "function", "member", "constant", "enumerator", "namespace", "file", "folder"):
            c = collections.Counter(r["style"] for r in rows if r["kind"] == k)
            tot = sum(c.values())
            print("| %s | %s |" % (k, ", ".join("%s %d%%" % (s, 100 * n // tot) for s, n in c.most_common(5))))


if __name__ == "__main__":
    main()
