#!/usr/bin/env python3
"""Finds what the docs say about the tree that is no longer true: dead links, missing paths, renamed identifiers.

The facelift moves and renames hundreds of files; the docs (60 files, 3,000+ path citations) are the spec and must
follow (docs/after-finishing/cleanup-plan.md, 7.3 and 9; docs/after-finishing/facelift-tools.md).

    tools/check_doc_paths.py                          list every miss, per class, per doc
    tools/check_doc_paths.py --baseline FILE          list only the misses that are not in FILE (exit 1 if any)
    tools/check_doc_paths.py --write-baseline FILE    store the current misses as the accepted ones
    tools/check_doc_paths.py --map docs/names.csv     also: doc mentions of identifiers (and file names) the map renames

It scans every `*.md` of the repository (docs/, README, AGENTS, CLAUDE...) for
  link     a markdown link `[text](target)` to a file that does not exist; `file.md#anchor` to a heading that does not
           exist (class `anchor`);
  path     a backticked token (or a token in a code block) that names a path: with a folder in it and an extension, or
           starting with a top-level folder of the repository (`engine/`, `docs/`, `tools/`, `data/`, `src/`...);
           tried relative to the doc, to the root, to `engine/`, to `engine/src/`, to each include root;
  name     a backticked bare file name with a source extension (`music_player.cpp`) that no tracked file has. This is
           the weak class: the docs also cite the ORIGINAL's file names (`ACT_node_action.cpp`, `k3d_videorenderer.cpp`
           from the exe's paths), which are right and are not in the tree: keep them in the baseline;
  renamed  (with --map) a whole-word mention of an old name of an approved or applied row, a doc that still says the
           old identifier or file name.
Paths into game data (`references/`, `out/`, `Data/`), absolute paths and URLs are not checked; neither are tokens with a
glob, a placeholder or an ellipsis in them.

Exit status 1 when there is a miss (or a new one with --baseline).
"""
import argparse
import collections
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402

EXT_ALT = "cpp|h|hpp|mm|py|sh|md|cmake|csv|metal|json|txt|inl|plist|yml"
RX_LINK = re.compile(r"(?<!\!)\[[^\]\n]*\]\(\s*<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\s*\)")
RX_TICK = re.compile(r"`([^`\n]+)`")
RX_PATHISH = re.compile(r"^(?:\.{0,2}/)?[A-Za-z0-9_][A-Za-z0-9_.+/-]*$")
TOP = ("engine/", "docs/", "tools/", "data/", "src/", "host/", "abi/", "gamecode/", "rabbids/", "core/", "reflx/",
       "gear/", "lyn/", ".claude/", "AGENTS.md", "CLAUDE.md", "README.md")
SKIP_PREFIX = ("references/", "out/", "orig/", "Data/", "http", "mailto:", "~", "/", "$", "engine/build", ".venv", "build/",
               "ZOMBI.app", "ghidra/")


def slug(heading):
    h = re.sub(r"`", "", heading.strip().lower())
    h = re.sub(r"[^\w\s-]", "", h, flags=re.U)
    return re.sub(r"\s+", "-", h.strip())


class Tree:
    def __init__(self):
        self.files = cc.git_files()
        self.fileset = set(self.files)
        self.dirs = set()
        for f in self.files:
            parts = f.split("/")
            for i in range(1, len(parts)):
                self.dirs.add("/".join(parts[:i]))
        self.base = collections.Counter(os.path.basename(f) for f in self.files)
        self.roots = ["", "engine", "engine/src", "engine/src/engine", "engine/shaders", "docs", "tools", "data", "engine/src/gamecode", "engine/src/host"]
        eng = "engine/src/engine"
        self.roots += sorted(d for d in self.dirs if d.startswith(eng + "/") and d.count("/") == eng.count("/") + 1)
        self.roots += ["engine/src/gamecode/rabbids", "engine/src/gamecode/reflx"]
        self.anchors = {}

    def exists(self, p):
        p = p.rstrip("/")
        return p in self.fileset or p in self.dirs

    def resolve(self, token, doc_dir):
        t = token.lstrip("./") if token.startswith("./") else token
        cands = [os.path.normpath(os.path.join(doc_dir, token)).replace("\\", "/")]
        for r in self.roots:
            cands.append((r + "/" + t) if r else t)
        return any(self.exists(c) for c in cands)

    def headings(self, path):
        if path not in self.anchors:
            s = set()
            counts = collections.Counter()
            fence = False
            try:
                for line in cc.read(path).split("\n"):
                    if line.lstrip().startswith("```"):
                        fence = not fence
                    m = re.match(r"^#{1,6}\s+(.*?)\s*#*\s*$", line)
                    if m and not fence:
                        sl = slug(m.group(1))
                        n = counts[sl]
                        counts[sl] += 1
                        s.add(sl if n == 0 else "%s-%d" % (sl, n))
                    for m in re.finditer(r'<a\s+(?:name|id)="([^"]+)"', line):
                        s.add(m.group(1))
            except OSError:
                pass
            self.anchors[path] = s
        return self.anchors[path]


def clean_token(tok):
    tok = tok.strip().strip(".,;:)(\"'")
    tok = re.sub(r"[:#]L?\d+(?:[-,]\d+)*$", "", tok)  # file.cpp:123, file.cpp#L12
    tok = re.sub(r":\d+(?:-\d+)?$", "", tok)
    return tok


def interesting(tok):
    if not tok or any(c in tok for c in "*?{}<>$|=\\[]") or "..." in tok or " " in tok:
        return False
    if tok.startswith(SKIP_PREFIX) or "://" in tok:
        return False
    if not RX_PATHISH.match(tok):
        return False
    if re.search(r"/(?:NN|XX|N|X|nn)[./]", tok) or re.search(r"[_/]NN\b", tok):
        return False
    return True


def scan_doc(tree, doc, text):
    """Yield (class, token, line) for the misses of one doc."""
    doc_dir = os.path.dirname(doc)
    fence = False
    for ln, line in enumerate(text.split("\n"), 1):
        if line.lstrip().startswith("```"):
            fence = not fence
            continue
        if not fence:
            for m in RX_LINK.finditer(line):
                target = m.group(1)
                if target.startswith(("http", "mailto:", "#")) or "://" in target:
                    if target.startswith("#"):
                        if slug_ok(tree, doc, target[1:]) is False:
                            yield "anchor", doc + target, ln
                    continue
                path, _, anchor = target.partition("#")
                path = path.split("?")[0]
                if not path or not re.search(r"[./]", path):
                    continue  # `v[i](x)` in a formula is no link
                rel = os.path.normpath(os.path.join(doc_dir, path)).replace("\\", "/")
                if path.startswith("/"):
                    rel = path.lstrip("/")
                if not tree.exists(rel):
                    yield "link", target, ln
                elif anchor and rel.endswith(".md") and anchor not in tree.headings(rel) and not re.fullmatch(r"L\d+(?:-L\d+)?", anchor):
                    yield "anchor", target, ln
            tokens = [m.group(1) for m in RX_TICK.finditer(line)]
        else:
            tokens = [w for w in re.split(r"\s+", line) if w.startswith(TOP[:6] + ("tools/",))]
        for raw in tokens:
            for tok in re.split(r"\s+(?:and|or|,)\s+|,\s*", raw) if not fence else [raw]:
                tok = clean_token(tok)
                if not interesting(tok):
                    continue
                has_dir = "/" in tok
                ext = re.search(r"\.(%s)$" % EXT_ALT, tok)
                if has_dir and (ext or tok.startswith(TOP)):
                    if tok.endswith("/"):
                        tok = tok.rstrip("/")
                    if not tree.resolve(tok, doc_dir):
                        yield "path", tok, ln
                elif not has_dir and ext:
                    if tree.base[tok] == 0 and not tree.exists(os.path.join(doc_dir, tok)):
                        yield "name", tok, ln


def slug_ok(tree, doc, anchor):
    if re.fullmatch(r"L\d+(?:-L\d+)?", anchor):
        return True
    return anchor in tree.headings(doc)


def renamed_mentions(tree, rows, docs):
    """Whole-word mentions in the docs of an old name of an approved/applied row."""
    olds = {}
    for r in rows:
        if r["status"] in ("approved", "applied") and r["new_name"] and r["new_name"] != r["old_name"]:
            old = r["old_name"]
            olds.setdefault(old, set()).add(r["new_name"])
    olds = {o: n for o, n in olds.items() if len(o) >= 5}
    if not olds:
        return []
    rx = re.compile(r"(?<![A-Za-z0-9_])(%s)(?![A-Za-z0-9_])" % "|".join(re.escape(o) for o in sorted(olds, key=len, reverse=True)))
    out = []
    for doc, text in docs:
        for ln, line in enumerate(text.split("\n"), 1):
            for m in rx.finditer(line):
                out.append((doc, "renamed", "%s (now %s)" % (m.group(1), "/".join(sorted(olds[m.group(1)]))), ln))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--baseline")
    ap.add_argument("--write-baseline")
    ap.add_argument("--map", help="docs/names.csv: also report mentions of renamed identifiers")
    ap.add_argument("--classes", default="link,anchor,path,name,renamed")
    ap.add_argument("--limit", type=int, default=0, help="print at most this many misses per class (0: all)")
    a = ap.parse_args(argv)
    classes = set(a.classes.split(","))
    tree = Tree()
    docs = []
    for f in tree.files:
        if f.endswith(".md"):
            docs.append((f, cc.read(f)))
    misses = []
    for doc, text in docs:
        for cls, tok, ln in scan_doc(tree, doc, text):
            misses.append((doc, cls, tok, ln))
    if a.map:
        import cleanup_names as nm
        rows = nm.load_map(a.map)
        misses += renamed_mentions(tree, [r for r in rows if r["kind"] not in ("file", "folder")], docs)
        # file and folder rows: the old path or old bare name
        for r in rows:
            if r["kind"] in ("file", "folder") and r["status"] in ("approved", "applied") and r["new_file"] and r["new_file"] != r["old_file"]:
                needle = r["old_file"].rstrip("/") if r["kind"] == "folder" else r["old_name"]
                rx = re.compile(r"(?<![A-Za-z0-9_./-])" + re.escape(needle) + r"(?![A-Za-z0-9_-])")
                for doc, text in docs:
                    if doc == "docs/names.csv":
                        continue
                    for ln, line in enumerate(text.split("\n"), 1):
                        if rx.search(line):
                            misses.append((doc, "renamed", "%s (now %s)" % (needle, r["new_file"] if r["kind"] == "folder" else r["new_name"]), ln))
    misses = [m for m in misses if m[1] in classes]
    key = lambda m: "%s\t%s\t%s" % (m[1], m[0], m[2])
    base = set()
    if a.baseline and os.path.exists(a.baseline):
        with open(a.baseline) as f:
            base = set(l.rstrip("\n") for l in f if l.strip())
    if a.write_baseline:
        with open(a.write_baseline, "w") as f:
            for k in sorted({key(m) for m in misses}):
                f.write(k + "\n")
        print("%d misses written to %s" % (len({key(m) for m in misses}), a.write_baseline))
        return 0
    new = [m for m in misses if key(m) not in base]
    by = collections.defaultdict(list)
    for m in new:
        by[m[1]].append(m)
    for cls in ("link", "anchor", "path", "name", "renamed"):
        ms = by.get(cls, [])
        if not ms:
            continue
        print("== %s: %d" % (cls, len(ms)))
        for doc, c, tok, ln in sorted(ms)[: a.limit or len(ms)]:
            print("  %s:%d  %s" % (doc, ln, tok))
    total = len(new)
    print("\n%d docs scanned, %d misses%s" % (len(docs), total, " not in the baseline (%d accepted)" % len(base) if a.baseline else ""))
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
