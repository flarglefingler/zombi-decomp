#!/usr/bin/env python3
"""The app's printed lines are an interface: which check scripts parse which line formats, and a check that they still do.

A third of the check scripts (docs/after-finishing/cleanup-plan.md, 1.9 and 6.1) run the app and read what it prints with
regular expressions. A facelift that renames a printed word, moves a log line or touches a diagnostic breaks one of them
silently. This tool lists the contract and checks it.

    tools/cleanup_output_contract.py generate                  write docs/after-finishing/output-contract.md
    tools/cleanup_output_contract.py check                     the literal parts of every regex still occur in the sources
    tools/cleanup_output_contract.py check --logs out/regress/new --against out/regress/base
                                                               every regex that matched a baseline log still matches
    tools/cleanup_output_contract.py check --baseline docs/after-finishing/output-contract-baseline.txt
                                                               only report what is not in the accepted list

How it reads a script (Python's `ast`, no execution): every `re.compile/search/match/fullmatch/findall/finditer/sub/
split` whose pattern is a string (constants, adjacent constants, a module-level constant name, the constant parts of an
f-string) and every `"text" in out` / `out.startswith("text")` on something named like an output (out, output, log,
text, line, stdout, stderr, result). The literal parts of a pattern (`view vignette: `, ` (strength `) are its anchors:
what the app has to print. A script is marked as running the app when it names ZOMBI, HEADLESS, subprocess or one of the
dev tools; the regress case that runs it is read from tools/regress.sh.

`check` (static): every anchor of 4 or more characters must occur in a string literal of engine/src (adjacent literals
joined, simple escapes undone), where the app's own text lives. An anchor that does not is either printed by the script
itself or by another tool, or the app's text changed: the baseline file lists the accepted ones; a new one is an error.
`check` (dynamic): with `--logs DIR --against BASE` every regex is run over the `*.log` and `*.txt` files of both
directories; a regex that matched in BASE and matches nothing in DIR is an error (the format drifted), a regex that
matches in both is `kept`, one that matches nowhere is `unexercised` (information).
"""
import argparse
import ast
import collections
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402

try:
    import re._parser as sre_parse  # Python 3.11+
except ImportError:  # pragma: no cover
    import sre_parse
OUT_DOC = os.path.join(cc.ROOT, "docs", "after-finishing", "output-contract.md")
BASELINE = os.path.join(cc.ROOT, "docs", "after-finishing", "output-contract-baseline.txt")
RE_FUNCS = {"compile", "search", "match", "fullmatch", "findall", "finditer", "sub", "subn", "split"}
OUTISH = ("out", "log", "text", "line", "stdout", "stderr", "result", "output")
RUNS_APP = re.compile(r"\b(HEADLESS|ZOMBI|zd_(?:physics|sound|dump|fire|nav|scr|scene|bink)|subprocess)\b")
FLAGS = {"I": re.I, "IGNORECASE": re.I, "M": re.M, "MULTILINE": re.M, "S": re.S, "DOTALL": re.S, "X": re.X, "VERBOSE": re.X}


def const_str(node, names):
    """A string from a constant expression: Constant, JoinedStr (constant parts), BinOp +, a module-level name."""
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        return node.value
    if isinstance(node, ast.JoinedStr):
        return "".join(v.value if isinstance(v, ast.Constant) else "\0" for v in node.values)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        a, b = const_str(node.left, names), const_str(node.right, names)
        return (a + b) if a is not None and b is not None else None
    if isinstance(node, ast.Name) and node.id in names:
        return names[node.id]
    return None


def flags_of(node):
    f = 0
    for n in ast.walk(node):
        if isinstance(n, ast.Attribute) and isinstance(n.value, ast.Name) and n.value.id == "re" and n.attr in FLAGS:
            f |= FLAGS[n.attr]
    return f


def anchors_of(pattern, minlen=4):
    """The literal runs of a regex, as the app has to print them."""
    pattern = pattern.replace("\0", ".*")
    try:
        tree = sre_parse.parse(pattern)
    except Exception:
        return [a for a in re.split(r"[^A-Za-z0-9 :_=,\-./'\"]+", pattern) if len(a) >= minlen]
    runs, cur = [], []

    def flush():
        # digits in a regex's literal run are usually a format's output (%08x, %d): the run is split there
        for part in re.split(r"[0-9]+", "".join(cur)):
            part = part.strip()
            if len(part) >= minlen:
                runs.append(part)
        cur.clear()

    def walk(seq):
        for op, av in seq:
            name = str(op)
            if name == "LITERAL":
                cur.append(chr(av))
            elif name == "SUBPATTERN":
                walk(av[-1])
            elif name in ("BRANCH",):
                flush()
                for alt in av[1]:
                    walk(alt)
                    flush()
            elif name in ("MAX_REPEAT", "MIN_REPEAT"):
                flush()
                if av[0] >= 1:
                    walk(av[2])
                    flush()
            else:
                flush()
        flush()
    walk(tree)
    return runs


def extract(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        src = f.read()
    try:
        tree = ast.parse(src)
    except SyntaxError:
        return None
    names = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            s = const_str(node.value, names)
            if s is not None:
                names[node.targets[0].id] = s
    items = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and isinstance(node.func.value, ast.Name) \
                and node.func.value.id == "re" and node.func.attr in RE_FUNCS and node.args:
            p = const_str(node.args[0], names)
            if p and len(p) >= 4:
                fl = 0
                for a in node.args[1:] + [k.value for k in node.keywords]:
                    fl |= flags_of(a)
                items.append({"kind": "regex", "pattern": p, "flags": fl, "line": node.lineno})
        elif isinstance(node, ast.Compare) and len(node.ops) == 1 and isinstance(node.ops[0], (ast.In, ast.NotIn)):
            left = const_str(node.left, names)
            right = node.comparators[0]
            nm = ast.unparse(right)
            if left and len(left.strip()) >= 5 and any(o in nm.lower() for o in OUTISH) and len(nm) < 60:
                items.append({"kind": "literal", "pattern": left, "flags": 0, "line": node.lineno})
        elif isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr in ("startswith", "find", "count", "index") \
                and node.args:
            left = const_str(node.args[0], names)
            nm = ast.unparse(node.func.value)
            if left and len(left.strip()) >= 5 and any(o in nm.lower() for o in OUTISH) and len(nm) < 60:
                items.append({"kind": "literal", "pattern": left, "flags": 0, "line": node.lineno})
    seen, out = set(), []
    for it in sorted(items, key=lambda i: (i["line"], i["pattern"])):
        k = (it["kind"], it["pattern"])
        if k in seen:
            continue
        seen.add(k)
        it["anchors"] = anchors_of(it["pattern"]) if it["kind"] == "regex" else [it["pattern"]]
        out.append(it)
    return {"runs_app": bool(RUNS_APP.search(src)), "items": out}


def regress_cases():
    """{script: [case names]} from the TEXTS table of tools/regress.sh."""
    cases = collections.defaultdict(list)
    with open(os.path.join(cc.ROOT, "tools", "regress.sh"), errors="replace") as f:
        for line in f:
            m = re.match(r'^\s*"([A-Za-z0-9_]+)\|([A-Za-z0-9_]+\.py)\b', line)
            if m:
                cases[m.group(2)].append(m.group(1))
    return cases


def all_scripts():
    return sorted(glob.glob(os.path.join(cc.ROOT, "tools", "check_*.py")) + glob.glob(os.path.join(cc.ROOT, "tools", "regress_*.py")))


def contract():
    cases = regress_cases()
    out = {}
    for p in all_scripts():
        name = os.path.basename(p)
        if name in ("check_comment_preservation.py", "check_doc_paths.py"):
            continue
        e = extract(p)
        if e is None:
            continue
        e["cases"] = cases.get(name, [])
        out[name] = e
    return out


def literal_corpus():
    """All string literals of engine/src (adjacent ones joined), simple escapes undone."""
    rx = re.compile(r'"((?:\\.|[^"\\\n])*)"(?:\s*"((?:\\.|[^"\\\n])*)")*')
    parts = []
    for rel in cc.git_files():
        if rel.startswith("engine/src/") and rel.endswith(cc.SOURCE_EXTS):
            text = cc.read(rel)
            for m in re.finditer(r'(?:"(?:\\.|[^"\\\n])*"\s*)+', text):
                lits = re.findall(r'"((?:\\.|[^"\\\n])*)"', m.group(0))
                s = "".join(lits)
                s = s.replace("\\n", "\n").replace("\\t", "\t").replace('\\"', '"').replace("\\\\", "\\")
                parts.append(s)
    return "\0".join(parts)


def anchor_misses(c, corpus):
    miss = []
    for script, e in c.items():
        if not e["runs_app"]:
            continue
        for it in e["items"]:
            for a in it["anchors"]:
                if len(a) >= 4 and a not in corpus:
                    miss.append((script, it["line"], a))
    return miss


def md_escape(s):
    s = s.replace("\0", "<...>").replace("\n", "\\n")
    return s if len(s) < 220 else s[:217] + "..."


def generate(path):
    c = contract()
    corpus = literal_corpus()
    miss = {(s, a) for s, l, a in anchor_misses(c, corpus)}
    lines = ["# Output contract: what the check scripts read from the app's output", "",
             "Generated by `tools/cleanup_output_contract.py generate`; do not edit by hand. The facelift "
             "([cleanup-plan.md](cleanup-plan.md), section 6) may not change a printed line a script below matches; "
             "`tools/cleanup_output_contract.py check` is the tripwire (the literal parts of every regex must still be in "
             "a string of `engine/src`; with `--logs`, every regex that matched a baseline log still matches).", ""]
    runs = {s: e for s, e in c.items() if e["runs_app"]}
    withre = {s: e for s, e in runs.items() if any(i["kind"] == "regex" for i in e["items"])}
    nreg = sum(1 for e in c.values() for i in e["items"] if i["kind"] == "regex")
    nlit = sum(1 for e in c.values() for i in e["items"] if i["kind"] == "literal")
    lines += ["| | count |", "|---|---|",
              "| check scripts read | %d |" % len(c),
              "| that run the app (name ZOMBI, HEADLESS, subprocess or a dev tool) | %d |" % len(runs),
              "| of those with a regular expression over what it prints | %d |" % len(withre),
              "| regular expressions in all scripts | %d |" % nreg,
              "| literal output checks (`\"text\" in out`) | %d |" % nlit,
              "| anchors (literal parts, 4+ characters) not found in `engine/src` strings | %d |" % len(miss), "",
              "An anchor marked `?` is not in a string literal of `engine/src`: the script prints it itself, or another "
              "tool does, or it is built from pieces. They are listed so that a reviewer knows the contract is not "
              "fully checkable there.", ""]
    for script in sorted(runs):
        e = runs[script]
        if not e["items"]:
            continue
        cases = ", ".join("`%s`" % x for x in e["cases"]) or "not in regress.sh"
        lines.append("## %s" % script)
        lines.append("")
        lines.append("regress case: %s" % cases)
        lines.append("")
        for it in e["items"]:
            tag = "regex" if it["kind"] == "regex" else "contains"
            fl = "".join(k for k, v in (("I", re.I), ("M", re.M), ("S", re.S)) if it["flags"] & v)
            lines.append("- line %d, %s%s: `%s`" % (it["line"], tag, (" (%s)" % fl) if fl else "", md_escape(it["pattern"]).replace("`", "'")))
            an = [a for a in it["anchors"] if len(a) >= 4]
            if an and it["kind"] == "regex":
                lines.append("  - prints: %s" % ", ".join("`%s`%s" % (md_escape(a).replace("`", "'"), " ?" if (script, a) in miss else "") for a in an[:8]))
        lines.append("")
    with open(path, "w") as f:
        f.write("\n".join(lines).rstrip("\n") + "\n")
    print("%d scripts run the app, %d with regexes; %d regexes, %d literal checks, %d anchors not in the sources -> %s"
          % (len(runs), len(withre), nreg, nlit, len(miss), os.path.relpath(path, cc.ROOT)))


def log_files(d):
    out = []
    for ext in ("*.log", "*.txt"):
        out += glob.glob(os.path.join(d, "**", ext), recursive=True)
    return sorted(out)


def log_matches(c, d):
    """{(script, index): number of files where the regex matches}"""
    texts = {}
    for p in log_files(d):
        try:
            with open(p, errors="replace") as f:
                texts[p] = f.read()
        except OSError:
            pass
    res = {}
    for script, e in c.items():
        for i, it in enumerate(e["items"]):
            if it["kind"] != "regex":
                continue
            try:
                rx = re.compile(it["pattern"].replace("\0", ".*?"), it["flags"] | re.M)
            except re.error:
                continue
            res[(script, i)] = sum(1 for t in texts.values() if rx.search(t))
    return res


def check(a):
    c = contract()
    errors = 0
    base = set()
    if a.baseline and os.path.exists(a.baseline):
        with open(a.baseline) as f:
            base = {l.rstrip("\n") for l in f if l.strip()}
    misses = anchor_misses(c, literal_corpus())
    keys = sorted({"%s\t%s" % (s, an) for s, l, an in misses})
    if a.write_baseline:
        with open(a.write_baseline, "w") as f:
            f.write("\n".join(keys) + "\n")
        print("%d accepted anchors written to %s" % (len(keys), a.write_baseline))
        return 0
    new = [k for k in keys if k not in base]
    for k in new:
        s, an = k.split("\t", 1)
        print("MISSING  %s: %r is no longer in any string of engine/src" % (s, an))
    errors += len(new)
    print("static: %d anchors checked in the sources, %d not found (%d accepted in the baseline), %d new"
          % (sum(len(i["anchors"]) for e in c.values() if e["runs_app"] for i in e["items"]), len(keys), len(keys) - len(new), len(new)))
    if a.logs:
        after = log_matches(c, a.logs)
        before = log_matches(c, a.against) if a.against else {}
        drift = [k for k, n in before.items() if n and not after.get(k)]
        for s, i in drift:
            print("DRIFT    %s line %d: %r matched %d baseline logs and matches none now" % (s, c[s]["items"][i]["line"], md_escape(c[s]["items"][i]["pattern"]), before[(s, i)]))
        errors += len(drift)
        kept = sum(1 for k, n in before.items() if n and after.get(k))
        print("dynamic: %d regexes matched in the baseline logs, %d still match, %d drifted; %d match no log at all"
              % (sum(1 for n in before.values() if n), kept, len(drift), sum(1 for k in after if not after[k] and not before.get(k))))
    return 1 if errors else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("generate")
    g.add_argument("--out", default=OUT_DOC)
    k = sub.add_parser("check")
    k.add_argument("--logs")
    k.add_argument("--against")
    k.add_argument("--baseline", default=BASELINE)
    k.add_argument("--write-baseline")
    a = ap.parse_args(argv)
    if a.cmd == "generate":
        generate(a.out)
        return 0
    return check(a)


if __name__ == "__main__":
    sys.exit(main())
