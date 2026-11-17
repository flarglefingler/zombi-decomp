#!/usr/bin/env python3
"""Merge the files of a group of docs/after-finishing/target-structure.csv into their target file (waves 4 and 5).

    tools/cleanup_merge.py --dry-run Rabbids/Behaviours/ActionBehaviours Rabbids/Behaviours/DeathBehaviours
    tools/cleanup_merge.py --apply   Rabbids/Behaviours/ActionBehaviours ...            (stems: a target without extension)
    tools/cleanup_merge.py --apply --folder Rabbids/Behaviours/Player                   (every merge group under a folder)

A group is the set of CSV rows that share a `new_path` (the `merge-into` rows and a `move` row that already has the
target's name). The headers become one header and the sources one source, in the order of the rows' `merge K/N` notes
(a `move` row first). The file a source is in now is the CSV's `final` path (`cleanup_target_map.map_destinations`), so
the relocations of the wave must be applied first. What it does, in this order:

  1. Each file is cut into its includes, its leading comments and the body inside `namespace Rabbids {`. A file that is
     not of that one shape (a second namespace, code outside it, an include in the middle) is kept verbatim as its own
     block and reported: it still compiles, and the report says where to look.
  2. The target is written: `#pragma once` (headers), a file comment that names every class and the files it was before,
     the includes (own header first, the system ones, then the project's, each once, none that points into the group),
     the forward declarations (`class X;`) of the parts once, then the parts in order, each with its own comments and
     code unchanged. A source's anonymous namespaces and helpers stay where they were: a name that two parts both define
     is a compile error, to be settled by hand (the report lists the anonymous-namespace names of every part).
  3. The old files are removed (`git rm`), the target is added.
  4. Every other source file's `#include` of an old header becomes the target's header (a duplicate that results is
     dropped); `engine/CMakeLists.txt` lists the target source once, where the first old source was.
  5. Docs, tools and comments: the targets are formatted (tools/format.sh), then a `name.cpp:LINE` citation of an old
     file becomes the target's name and the line the cited line has there (matched by text, so a citation survives the
     reordering of the files; a line the formatter rewrote lands on the first line of its block); then a module-relative
     path of an old file (`Rabbids/Behaviours/Player/behaviour_aim.cpp`) and a bare distinctive file name
     (`behaviour_aim.cpp`: an underscore in it) become the target's. A citation that names no unique old file is listed.
  6. The CSV: the finished `merge-into` rows become `move` rows (the target is their path; `docs/names.csv` records the
     renames and is not touched).

Nothing is built or formatted here: run `tools/format.sh`, the build, `cleanup_fingerprint.py compare --by-function` and
`cleanup_line_refs.py --apply` after it (docs/after-finishing/facelift-tools.md, 7).
"""
import argparse
import collections
import csv
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402
import cleanup_target_map as tm  # noqa: E402

CSV = os.path.join(cc.ROOT, "docs/after-finishing/target-structure.csv")
SRC = "engine/src/"
INCLUDE = re.compile(r'^\s*#\s*include\s+([<"])([^>"\n]+)[>"].*$')
OPEN_NS = re.compile(r"^namespace ([A-Za-z_][\w:]*) \{\s*$")  # `namespace Rabbids {`, `namespace LyN::MotionLibrary {`
CLOSE_NS = re.compile(r"^\}\s*// namespace ([A-Za-z_][\w:]*)\s*$")
INCLUDE_ROOTS = ("", "Rabbids/", "Gear/", "Abi/", "LyN/")  # the spellings an #include may have (LyN's are module-relative)
FWD = re.compile(r"^(class|struct) [A-Za-z_]\w*;\s*$")
CLASS = re.compile(r"^(?:class|struct) ([A-Za-z_]\w*)\b(?![^{;]*;\s*$)")
ANON = re.compile(r"^namespace \{")
PRAGMA = re.compile(r"^\s*#\s*pragma\s+(?!once\b)")
SKIP_TEXT = ("docs/names.csv", "docs/after-finishing/target-structure.csv", "docs/after-finishing/target-structure-relocations.csv")
SKIP_PREFIX = ("tools/cleanup_", "tools/test_cleanup", "tools/check_doc_paths", "tools/check_comment_preservation")
TEXT_EXTS = (".md", ".py", ".sh", ".txt", ".csv", ".cmake", ".json", ".yml", ".yaml", ".toml", ".in", ".h", ".cpp", ".mm")


def merge_order(row):
    m = re.search(r"merge (\d+)/(\d+)", row["notes"])
    return int(m.group(1)) if m else 0


class Part:
    """One source file of a group, cut into the pieces the merge needs."""

    def __init__(self, old, path, text):
        self.old, self.path, self.text = old, path, text
        self.includes = []  # [(bracket, name)] of the prelude
        self.pre = []  # comment lines before `namespace X {`
        self.inner = []  # the lines inside it
        self.verbatim = None  # the whole body when the file is not of the usual shape
        self.notes = []
        self.parse()

    def parse(self):
        lines = self.text.split("\n")
        i = 0
        lead = []  # comments and pragmas among the includes (a file that opens with a comment, then its includes)
        while i < len(lines):
            line = lines[i]
            m = INCLUDE.match(line)
            if m:
                self.includes.append((m.group(1), m.group(2)))
            elif line.strip() in ("", "#pragma once"):
                pass
            elif line.lstrip().startswith("//") or PRAGMA.match(line):
                lead.append(line)
            else:
                break
            i += 1
        body = lead + lines[i:]
        while body and not body[-1].strip():
            body.pop()
        first = next((OPEN_NS.match(l) for l in body if OPEN_NS.match(l)), None)
        self.namespace = first.group(1) if first else "Rabbids"
        opens = [k for k, l in enumerate(body) if (OPEN_NS.match(l) or [0, 0])[1] == self.namespace]
        closes = [k for k, l in enumerate(body) if (CLOSE_NS.match(l) or [0, 0])[1] == self.namespace]
        if len(opens) == 1 and len(closes) == 1 and opens[0] < closes[0] and closes[0] == len(body) - 1:
            pre = body[:opens[0]]
            if all(l.strip() == "" or l.lstrip().startswith("//") or PRAGMA.match(l) for l in pre):
                self.pre = pre
                self.inner = body[opens[0] + 1:closes[0]]
                while self.inner and not self.inner[0].strip():
                    self.inner.pop(0)
                while self.inner and not self.inner[-1].strip():
                    self.inner.pop()
                if any(INCLUDE.match(l) for l in self.inner):
                    self.notes.append("an #include inside the namespace")
                return
        self.verbatim = body
        self.notes.append("not the usual shape (one `namespace X {` block and nothing else): kept as it is")

    def classes(self):
        out = []
        depth = 0
        for l in self.inner if self.verbatim is None else self.verbatim:
            if depth == 0:
                m = CLASS.match(l)
                if m:
                    out.append(m.group(1))
            depth += l.count("{") - l.count("}")
        return out

    def anon_names(self):
        """The names declared directly in the part's anonymous namespaces (for the clash report)."""
        names = []
        lines = self.inner if self.verbatim is None else self.verbatim
        inside = False
        depth = 0
        for l in lines:
            if not inside and ANON.match(l):
                inside, depth = True, 0
            if inside:
                if depth == 1:
                    m = re.search(r"\b([A-Za-z_]\w*)\s*(?:\(|=|\{|;|\[)", l)
                    if m and not l.lstrip().startswith(("//", "template", "}", "#")):
                        names.append(m.group(1))
                depth += l.count("{") - l.count("}")
                if depth <= 0:
                    inside = False
        return names


class Group:
    def __init__(self, new_path, rows, final):
        self.new_path = new_path
        self.rows = sorted(rows, key=lambda r: (merge_order(r), r["old_path"]))
        self.final = final
        self.ext = os.path.splitext(new_path)[1]

    def stem(self):
        return os.path.splitext(self.new_path)[0]

    def source_paths(self):
        out = []
        for r in self.rows:
            p = self.final[r["old_path"]]
            if p not in out:
                out.append(p)
        return out


def module_relative(path):
    return path[len(SRC):] if path.startswith(SRC) else path


def include_name(path):
    """How an #include spells a path: module-relative, and LyN's modules without the `LyN/` (the include root src/LyN)."""
    p = module_relative(path)
    return p[len("LyN/"):] if p.startswith("LyN/") else p


def wave_of(path):
    return 5 if module_relative(path).startswith(("LyN/", "Gear/", "Abi/")) else 4


def build_groups(rows, final, stems=None, folder=None):
    by_new = collections.OrderedDict()
    for r in rows:
        by_new.setdefault(r["new_path"], []).append(r)
    groups = collections.OrderedDict()
    for new, rs in by_new.items():
        if not any(r["action"] == "merge-into" for r in rs):
            continue
        stem = module_relative(os.path.splitext(new)[0])
        if stems and stem not in stems:
            continue
        if folder and not module_relative(new).startswith(folder.rstrip("/") + "/"):
            continue
        groups[new] = Group(new, rs, final)
    return groups


def file_comment(group, parts):
    """The generated file comment: the classes and what each was before. The rewrite commit improves the wording."""
    target = os.path.splitext(os.path.basename(group.new_path))[0]
    classes = []
    for p in parts:
        classes += p.classes()
    kind = "header" if group.ext == ".h" else "source"
    lines = ["// %s (%s): %s." % (target, kind, ", ".join(classes) if classes else "see the parts below"),
             "// Folded together in wave %d from the files below (docs/after-finishing/target-structure.csv); each part keeps its" % wave_of(group.new_path),
             "// own comments, addresses and markers:"]
    for p in parts:
        name = os.path.basename(p.path)
        cls = p.classes()
        lines.append("//   %-34s %s" % (name, ", ".join(cls) if cls else "(no class of its own)"))
    return lines


def mapped_include(name, includer_dir, mapping, roots):
    """The target header an include of an old header becomes (or None)."""
    for root in roots:
        if root and not name.startswith(root):
            p = root + name
        else:
            p = name
        if p in mapping:
            return mapping[p]
    p = os.path.normpath(os.path.join(includer_dir, name))
    return mapping.get(p)


def compose(group, parts, header_target, mapping, in_group, own_headers=()):
    """The text of the merged file."""
    is_header = group.ext == ".h"
    out = []
    if is_header:
        out += ["#pragma once", ""]
    inc_own = None
    includes = []
    seen = set()

    def add(bracket, name):
        key = (bracket, name)
        if key not in seen:
            seen.add(key)
            includes.append(key)

    if not is_header and (os.path.exists(os.path.join(cc.ROOT, header_target)) or header_target in own_headers):
        inc_own = include_name(header_target)
        seen.add(('"', inc_own))
    for p in parts:
        for bracket, name in p.includes:
            if bracket == '"':
                new = mapped_include(name, os.path.dirname(p.path), mapping, INCLUDE_ROOTS)
                if new:
                    name = include_name(new)
                if name in in_group or name == include_name(header_target):
                    continue  # the header is in the file now
            add(bracket, name)
    system = [i for i in includes if i[0] == "<"]
    project = [i for i in includes if i[0] == '"']
    block = []
    if inc_own:
        block.append('#include "%s"' % inc_own)
        block.append("")
    if system:
        block += ["#include <%s>" % n for _, n in system] + [""]
    if project:
        block += ['#include "%s"' % n for _, n in project] + [""]
    out += block
    out += file_comment(group, parts) + [""]
    ns = next((p.namespace for p in parts if p.verbatim is None), parts[0].namespace)
    out += ["namespace %s {" % ns, ""]
    current = ns  # a part in another namespace (`LyN::MotionLibrary::Gjk` among `LyN::MotionLibrary` ones) is wrapped on its own
    fwd = []
    for p in parts:
        if p.verbatim is None:
            for l in p.inner:
                if FWD.match(l) and l not in fwd:
                    fwd.append(l)
    if is_header and fwd:
        out += fwd + [""]
    for n, p in enumerate(parts):
        if p.verbatim is None and p.namespace != current:
            out += ["}  // namespace %s" % current, "", "namespace %s {" % p.namespace, ""]
            current = p.namespace
        if p.verbatim is None:
            pre = list(p.pre)
            while pre and not pre[0].strip():
                pre.pop(0)
            while pre and not pre[-1].strip():
                pre.pop()
            inner = [l for l in p.inner if not (is_header and FWD.match(l))]
            while inner and not inner[0].strip():
                inner.pop(0)
            out += pre + inner
        else:
            out += ["}  // namespace %s" % current, ""] + p.verbatim + ["", "namespace %s {" % current]
        out.append("")
    out += ["}  // namespace %s" % current, ""]
    text = "\n".join(out)
    return re.sub(r"\n{3,}", "\n\n", text)


def rewrite_includes(text, includer, mapping):
    """The text with its `#include`s of old headers pointed at the target headers, a duplicate dropped."""
    out, seen, changed = [], set(), False
    for line in text.split("\n"):
        m = re.match(r'^(\s*#\s*include\s+")([^"\n]+)(".*)$', line)
        if m:
            new = mapped_include(m.group(2), os.path.dirname(includer), mapping, INCLUDE_ROOTS)
            if new:
                name = include_name(new)
                line = m.group(1) + name + m.group(3)
                if name in seen:
                    changed = True
                    continue
                changed = True
            seen.add(m.group(2) if not new else include_name(new))
        out.append(line)
    return "\n".join(out), changed


RX_CITE = re.compile(r"((?:[\w.+-]+/)*[\w.+-]+\.(?:cpp|h|mm)):(\d+)(?:-(\d+))?\b")


def resolve_old(spelling, old_to_target):
    """The old path (a key of `old_to_target`) that a citation's file spelling names, or None."""
    cands = [o for o in old_to_target if o == spelling or o.endswith("/" + spelling)]
    return cands[0] if len(cands) == 1 else None


def new_spelling(spelling, old, target):
    """The target's path spelled as the citation spelled the old one (bare name, module-relative, repo-relative)."""
    if "/" not in spelling:
        return os.path.basename(target)
    prefix = old[:len(old) - len(spelling)]
    if target.startswith(prefix):
        return target[len(prefix):]
    return module_relative(target)


def line_map(old_lines, new_lines):
    """[0, new line of old line 1, ...] (1-based): a line that is in the new file maps to its place, any other to the
    new line of the nearest line before it that is."""
    import difflib
    sm = difflib.SequenceMatcher(None, old_lines, new_lines, autojunk=False)
    out = [0] * (len(old_lines) + 1)
    for i, j, n in sm.get_matching_blocks():
        for k in range(n):
            out[i + k + 1] = j + k + 1
    last = 1
    for i in range(1, len(out)):
        if out[i]:
            last = out[i]
        else:
            out[i] = last
    return out


def property_statements(cmake_text):
    """[(start, end, files text, properties text)] of every `set_source_files_properties(... PROPERTIES ...)`."""
    out = []
    for m in re.finditer(r"set_source_files_properties\((.*?)\)", cmake_text, re.S):
        body = m.group(1)
        if "PROPERTIES" in body:
            files, props = body.split("PROPERTIES", 1)
            out.append((m.start(1), m.start(1) + len(files), files, props.strip()))
    return out


def flagged_sources(cmake_text):
    """{src path: the properties text it gets} (`COMPILE_OPTIONS "-ffp-contract=off"` for the arithmetic files)."""
    out = {}
    for _, _, files, props in property_statements(cmake_text):
        for f in files.split():
            out[f] = props
    return out


def rewrite_properties(cmake_text, olds):
    """The CMake text with the old sources of `olds` ({module-relative old path: target}) replaced by the target in every
    `set_source_files_properties` list (once per list). Returns (text, [group reports])."""
    old_src = {"src/" + o: "src/" + module_relative(t) for o, t in olds.items()}
    flagged = flagged_sources(cmake_text)
    reports = collections.defaultdict(lambda: {"flagged": [], "plain": []})
    for o, t in old_src.items():
        reports[t]["flagged" if o in flagged else "plain"].append(o)
    out = cmake_text
    for start, end, files, props in reversed(property_statements(cmake_text)):
        seen = set()
        pieces = re.split(r"(\s+)", files)
        new = []
        for piece in pieces:
            tgt = old_src.get(piece, piece)
            if tgt != piece or piece in old_src.values():
                if tgt in seen:
                    if new and new[-1].isspace():
                        new.pop()  # the white space before the dropped path
                    continue
                seen.add(tgt)
            new.append(tgt)
        out = out[:start] + "".join(new) + out[end:]
    return out, reports


def report_flags(reports):
    for target, r in sorted(reports.items()):
        if r["flagged"] and r["plain"]:
            print("    MIXED -ffp-contract=off: %s is flagged for %s, not for %s: the merged file takes the flag; judge the "
                  "unflagged parts by assembly (cleanup_asm_compare.py)" % (target, ", ".join(sorted(os.path.basename(x) for x in r["flagged"])),
                                                                            ", ".join(sorted(os.path.basename(x) for x in r["plain"]))))
        elif r["flagged"]:
            print("    flag kept: %s (-ffp-contract=off)" % target)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stems", nargs="*", help="targets without extension, module-relative (Rabbids/Behaviours/PlayerArms)")
    ap.add_argument("--folder", default="", help="every merge group whose target is under this folder (module-relative)")
    ap.add_argument("--csv", default=CSV)
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-format", action="store_true", help="do not run tools/format.sh on the targets before the line "
                    "citations are mapped")
    a = ap.parse_args(argv)
    if not (a.apply or a.dry_run):
        ap.error("--apply or --dry-run")
    rows = tm.read_map(a.csv)
    dirs, final = tm.map_destinations(rows)
    groups = build_groups(rows, final, set(a.stems), a.folder)
    if not groups:
        print("no merge group matches")
        return 1
    # the old paths and what each becomes
    header_of = {}
    for g in groups.values():
        if g.ext == ".h":
            header_of[g.stem()] = g.new_path
    mapping = {}  # old tree path (and module-relative) -> target path, for headers
    old_to_target = {}  # every old path -> target path (any extension)
    for g in groups.values():
        for p in g.source_paths():
            old_to_target[p] = g.new_path
            if p.endswith(".h"):
                mapping[p] = g.new_path
                mapping[module_relative(p)] = g.new_path
                mapping[include_name(p)] = g.new_path
    problems = 0
    composed = {}
    for g in groups.values():
        parts = []
        for p in g.source_paths():
            if not os.path.exists(os.path.join(cc.ROOT, p)):
                print("MISSING  %s (group %s): apply the relocations first" % (p, g.new_path))
                problems += 1
                continue
            parts.append(Part(p, p, cc.read(p)))
        if problems:
            continue
        in_group = {include_name(p) for p in g.source_paths() if p.endswith(".h")}
        header_target = header_of.get(g.stem(), g.stem() + ".h")
        text = compose(g, parts, header_target, mapping, in_group, set(header_of.values()))
        composed[g.new_path] = (g, parts, text)
        print("%s  <-  %s" % (module_relative(g.new_path), ", ".join(os.path.basename(p.path) for p in parts)))
        for p in parts:
            for n in p.notes:
                print("    NOTE %s: %s" % (os.path.basename(p.path), n))
        if g.ext != ".h":
            seen = collections.defaultdict(list)
            for p in parts:
                for n in p.anon_names():
                    seen[n].append(os.path.basename(p.path))
            for n, fs in sorted(seen.items()):
                if len(set(fs)) > 1:
                    print("    CLASH? the name `%s` is in the anonymous namespace of %s" % (n, ", ".join(sorted(set(fs)))))
    if problems:
        return 1
    if a.dry_run:
        print("%d targets from %d files (dry run: nothing written)" % (len(composed), len(old_to_target)))
        return 0
    # write the targets, remove the old files
    for new, (g, parts, text) in composed.items():
        cc.write(new, text)
    for old, new in old_to_target.items():
        if old != new and os.path.exists(os.path.join(cc.ROOT, old)):
            subprocess.run(["git", "rm", "-q", "-f", old], cwd=cc.ROOT, check=True)
    subprocess.run(["git", "add"] + list(composed), cwd=cc.ROOT, check=True)
    # includes in every other source file
    touched = 0
    for f in cc.git_files():
        if not f.endswith(cc.SOURCE_EXTS) or not f.startswith(SRC) or f in composed:
            continue
        text = cc.read(f)
        if "#" not in text:
            continue
        new, changed = rewrite_includes(text, f, mapping)
        if changed and new != text:
            cc.write(f, new)
            touched += 1
    print("includes rewritten in %d files" % touched)
    # CMake
    lines = cc.read("engine/CMakeLists.txt").split("\n")
    out, placed = [], set()
    olds = {module_relative(o): n for o, n in old_to_target.items() if o.endswith((".cpp", ".mm"))}
    olds_all = olds
    for line in lines:
        s = line.strip()
        if s.startswith("src/") and s[4:] in olds:
            target = module_relative(olds[s[4:]])
            if target not in placed:
                placed.add(target)
                out.append(line.replace(s, "src/" + target))
            continue
        out.append(line)
    text, reports = rewrite_properties("\n".join(out), {o: n for o, n in olds_all.items()})
    cc.write("engine/CMakeLists.txt", text)
    report_flags(reports)
    # the line of every old line in the formatted target (for the `name.cpp:LINE` citations)
    if os.path.exists(os.path.join(cc.ROOT, "tools/format.sh")) and not a.no_format:
        subprocess.run([os.path.join(cc.ROOT, "tools/format.sh")] + list(composed), cwd=cc.ROOT, check=True,
                       capture_output=True)
        subprocess.run(["git", "add"] + list(composed), cwd=cc.ROOT, check=True)
    linemaps = {}
    for new, (g, parts, text) in composed.items():
        new_lines = cc.read(new).split("\n")
        for part in parts:
            linemaps[part.path] = line_map(part.text.split("\n"), new_lines)
    # docs, tools and comments
    pairs = []
    for old, new in old_to_target.items():
        pairs.append((module_relative(old), module_relative(new)))
        if include_name(old) != module_relative(old) and include_name(old) != include_name(new):
            pairs.append((include_name(old), include_name(new)))  # LyN's module-relative spelling (no `LyN/`)
    bare = {}
    for old, new in old_to_target.items():
        b = os.path.basename(old)
        if "_" in b and b != os.path.basename(new):
            bare.setdefault(b, set()).add(os.path.basename(new))
    cites = []
    cited = 0
    changed_files = 0
    for f in cc.git_files():
        if f in SKIP_TEXT or f.startswith(SKIP_PREFIX) or not f.endswith(TEXT_EXTS):
            continue
        if f == "engine/CMakeLists.txt":
            continue
        try:
            text = cc.read(f)
        except OSError:
            continue

        def cite(m):
            nonlocal cited
            old = resolve_old(m.group(1), old_to_target)
            if old is None:
                return m.group(0)
            if old not in linemaps:
                return m.group(0)
            first = int(m.group(2))
            last = m.group(3)
            lm = linemaps[old]
            first = lm[first] if 1 <= first <= len(lm) else first
            tail = ""
            if last:
                n2 = int(last)
                tail = "-%d" % (lm[n2] if 1 <= n2 <= len(lm) else n2)
            cited += 1
            return "%s:%d%s" % (new_spelling(m.group(1), old, old_to_target[old]), first, tail)

        new = RX_CITE.sub(cite, text) if ":" in text else text
        for old, tgt in sorted(pairs, key=lambda x: -len(x[0])):
            if old in new:
                new = re.sub(r"(?<![\w])" + re.escape(old) + r"(?![\w])", tgt, new)
        for b, tgts in bare.items():
            if b in new and len(tgts) == 1:
                new = re.sub(r"(?<![\w.])" + re.escape(b) + r"(?![\w])", next(iter(tgts)), new)
        for m in RX_CITE.finditer(text):
            if resolve_old(m.group(1), old_to_target) is None and os.path.basename(m.group(1)) in bare:
                cites.append("%s: %s" % (f, m.group(0)))
        if new != text:
            cc.write(f, new)
            changed_files += 1
    print("paths in docs, tools and comments rewritten in %d files, %d line citations mapped" % (changed_files, cited))
    for c in cites:
        print("LINE CITATION to fix by hand:  " + c)
    # the CSV (rows are handled as lists: a note may have an unquoted comma, which makes a row longer)
    with open(a.csv, newline="") as fh:
        table = list(csv.reader(fh))
    head = table[0]
    col = {name: i for i, name in enumerate(head)}
    for row in table[1:]:
        if len(row) > col["new_path"] and row[col["new_path"]] in composed and row[col["action"]] == "merge-into":
            row[col["action"]] = "move"
            row[col["merge_group"]] = ""
            note = ",".join(row[col["notes"]:])
            del row[col["notes"]:]
            row.append("merged in wave %d (%s)" % (wave_of(row[col["new_path"]]), re.sub(r"; ?file=[^;]+", "", note).strip()))
    with open(a.csv, "w", newline="") as fh:
        csv.writer(fh, lineterminator="\n").writerows(table)
    print("%d targets written, %d old files removed" % (len(composed), len([o for o, n in old_to_target.items() if o != n])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
