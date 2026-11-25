#!/usr/bin/env python3
"""Apply the approved rows of docs/names.csv to the source with clangd's `textDocument/rename`.

A rename that follows the compiler's own idea of "the same symbol": a method, its overrides, its declaration and
every use in every translation unit, and nothing else called the same (docs/after-finishing/cleanup-plan.md, 7.1 and
7.2; docs/after-finishing/facelift-tools.md). Files and folders are moved by tools/cleanup_move.py instead.

    tools/cleanup_rename.py --dry-run                      the edit counts per row and per file; nothing is written
    tools/cleanup_rename.py --apply [--mark-applied]       write the edits; mark the rows `applied` in docs/names.csv
    tools/cleanup_rename.py --apply --docs rewrite --comments rewrite     also fix the names in docs/tools/comments
    tools/cleanup_rename.py --dry-run --path engine/src/rabbids/music --kind type,method

Needs the compile database (`cmake -S engine -B engine/build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) and clangd.
Nothing is installed: Apple's clangd is enough.

How a row is found. The census row says the scope and the file where the symbol is declared or defined. Every code
token with that spelling in that file (and its .h/.cpp twin) whose C++ scope (`namespace::Class`, from the brace
structure, plus an `X::` qualifier) equals the row's scope is a candidate position. clangd renames the symbol at a
candidate position; a position inside an earlier edit is skipped, so overloads and the declaration/definition pair cost
one request each. The files that mention the old name (a whole-word search over the sources) are opened first, so
clangd's own index of the open files knows every use without a background index of the whole project.

What clangd cannot see, and what this script does about it:
  - comments, string literals, docs, scripts, CMake: reported per row (`--docs`, `--comments`, `--tools` choose
    `report` or `rewrite`; strings are never rewritten: they may be reflected field names or printed lines). A
    rewrite only happens for a name that is unambiguous (every symbol of that spelling is in the map with one new
    name) and distinctive (an underscore, or mixed case of 6 or more letters); anything else is only listed;
  - code outside clangd's reach (a macro body, a name in a generated header, a file the compile database lacks):
    after the edits a whole-word scan of the code finds what is left; `--fallback token` rewrites those by token
    when the old name is globally unique, otherwise they are listed and the build must say.
  - virtual overrides: clangd renames a whole override hierarchy, which can reach far outside a module. Rows whose
    evidence says `virtual-override` are skipped unless `--overrides` is given.
  - `--token-only` (wave 2: removing the `zd_` prefix) does not start clangd at all: every code token of an old
    spelling is renamed in every source file, and the comments with `--comments rewrite`; strings never. It is exact
    for a spelling that means one thing everywhere (`zd_Update` is one virtual slot, renamed in the base class and in
    every override on both sides of the engine/gamecode boundary at once) and it applies every approved row of a
    spelling together, whatever `--path` says. A name that must be different in two scopes is not for this mode:
    the validator names those (a collision in a scope) and clangd's per-symbol rows handle them. The compiler, the
    object fingerprint and the census check are the judges of what the token rename cannot know (a new name that
    meets another overload).
Never touched: names of rows whose status is not approved, names in the reserved list (the validator refuses the map),
`ZD_*` variables, regress case names.
"""
import argparse
import bisect
import collections
import json
import os
import queue
import re
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402
import cleanup_names as nm  # noqa: E402

KIND_ORDER = ["namespace", "type", "function", "method", "member", "constant", "enumerator"]
LANG = {".h": "cpp", ".hpp": "cpp", ".cpp": "cpp", ".inl": "cpp", ".mm": "objective-cpp", ".m": "objective-c", ".c": "c"}


# ---------------------------------------------------------------------------------------------------------------
# A small LSP client for clangd


class Clangd:
    def __init__(self, build_dir, jobs=2, background_index=False, log=None):
        self.root = os.path.realpath(cc.ROOT)  # clangd reports canonical paths (/tmp is /private/tmp on macOS)
        cmd = ["clangd", "--compile-commands-dir=" + build_dir, "-j=%d" % jobs, "--log=error", "--pch-storage=disk",
               "--clang-tidy=false", "--rename-file-limit=0", "--limit-references=0", "--limit-results=0",
               "--header-insertion=never", "--background-index=%s" % ("true" if background_index else "false"),
               "--background-index-priority=low"]
        self.err = open(log or os.devnull, "w")  # closed with the process
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err, cwd=self.root)
        self.next_id = 0
        self.waiting = {}
        self.lock = threading.Lock()
        self.progress = {}
        self.diagnostics = {}
        self.opened = {}
        threading.Thread(target=self._reader, daemon=True).start()
        r = self.request("initialize", {
            "processId": os.getpid(), "rootUri": "file://" + self.root, "workspaceFolders": [
                {"uri": "file://" + self.root, "name": "zd"}],
            "capabilities": {"textDocument": {"rename": {"prepareSupport": True}},
                             "window": {"workDoneProgress": True}}}, timeout=120)
        self.notify("initialized", {})

    def _send(self, obj):
        body = json.dumps(obj).encode()
        with self.lock:
            self.p.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
            self.p.stdin.flush()

    def _reader(self):
        out = self.p.stdout
        while True:
            headers = {}
            while True:
                line = out.readline()
                if not line:
                    for q in list(self.waiting.values()):
                        q.put({"error": {"message": "clangd exited"}})
                    return
                line = line.decode().strip()
                if not line:
                    break
                k, _, v = line.partition(":")
                headers[k.lower()] = v.strip()
            body = out.read(int(headers.get("content-length", 0)))
            msg = json.loads(body)
            if "method" in msg and "id" in msg:  # a request from the server: answer with an empty result
                res = [{}] * len(msg.get("params", {}).get("items", [])) if msg["method"] == "workspace/configuration" else None
                self._send({"jsonrpc": "2.0", "id": msg["id"], "result": res})
            elif "id" in msg:
                q = self.waiting.pop(msg["id"], None)
                if q:
                    q.put(msg)
            elif msg.get("method") == "textDocument/publishDiagnostics":
                self.diagnostics[msg["params"]["uri"]] = msg["params"]["diagnostics"]
            elif msg.get("method") == "$/progress":
                p = msg["params"]
                self.progress[p["token"]] = p["value"].get("kind")

    def request(self, method, params, timeout=600):
        self.next_id += 1
        i = self.next_id
        q = queue.Queue()
        self.waiting[i] = q
        self._send({"jsonrpc": "2.0", "id": i, "method": method, "params": params})
        try:
            msg = q.get(timeout=timeout)
        except queue.Empty:
            raise RuntimeError("clangd: no answer to %s in %d s" % (method, timeout))
        if "error" in msg:
            raise ClangdError(msg["error"].get("message", str(msg["error"])))
        return msg.get("result")

    def notify(self, method, params):
        self._send({"jsonrpc": "2.0", "method": method, "params": params})

    def open(self, rel, text):
        uri = "file://" + os.path.join(self.root, rel)
        ext = os.path.splitext(rel)[1]
        self.opened[rel] = text
        self.notify("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": LANG.get(ext, "cpp"),
                                                                "version": 1, "text": text}})

    def wait_ready(self):
        """Block until every open file's AST (and with it clangd's index of the file) is built: the dynamic index
        only knows a file's references once it has been parsed, and a rename asked earlier misses its uses."""
        for rel in list(self.opened):
            self.request("textDocument/documentSymbol", {"textDocument": {"uri": "file://" + os.path.join(self.root, rel)}})

    def close_all(self):
        for rel in list(self.opened):
            self.notify("textDocument/didClose", {"textDocument": {"uri": "file://" + os.path.join(self.root, rel)}})
        self.opened.clear()

    def rename(self, rel, line, col, new):
        uri = "file://" + os.path.join(self.root, rel)
        return self.request("textDocument/rename", {"textDocument": {"uri": uri}, "position": {"line": line, "character": col},
                                                    "newName": new})

    def prepare(self, rel, line, col):
        uri = "file://" + os.path.join(self.root, rel)
        return self.request("textDocument/prepareRename", {"textDocument": {"uri": uri}, "position": {"line": line, "character": col}})

    def stop(self):
        try:
            self.request("shutdown", None, timeout=20)
            self.notify("exit", None)
        except Exception:
            pass
        try:
            self.p.wait(timeout=10)
        except Exception:
            self.p.kill()


class ClangdError(RuntimeError):
    pass


# ---------------------------------------------------------------------------------------------------------------
# Positions and edits


def utf16_col(line_text, idx):
    return len(line_text[:idx].encode("utf-16-le", errors="surrogatepass")) // 2


def from_utf16_col(line_text, col):
    n = 0
    for i, ch in enumerate(line_text):
        if n >= col:
            return i
        n += 2 if ord(ch) > 0xFFFF else 1
    return len(line_text)


class Source:
    """One file's text with the lookups the applier needs."""

    def __init__(self, rel, text):
        self.rel, self.text = rel, text
        self.lines = text.split("\n")
        self.starts = [0]
        for l in self.lines[:-1]:
            self.starts.append(self.starts[-1] + len(l) + 1)

    def lc(self, off):
        i = bisect.bisect_right(self.starts, off) - 1
        return i, utf16_col(self.lines[i], off - self.starts[i])

    def off(self, line, col):
        return self.starts[line] + from_utf16_col(self.lines[line], col)


def scope_index(text):
    """For every offset of `text` the scope at its start, as a sorted list of (offset, scope) change points."""
    mask = cc.same_length_code_mask(text)
    stack, head, pts = [], 0, [(0, "")]
    ns_rx = re.compile(r"(?:^|[\s;}])namespace\s+((?:[A-Za-z_]\w*::)*[A-Za-z_]\w*)\s*$")
    ty_rx = re.compile(r"(?:^|[\s;}>])(?:class|struct|union)\s+(?:\[\[[^\]]*\]\]\s*)?([A-Za-z_]\w*)\s*(?:final\s*)?(?::[^{};]*)?$")
    en_rx = re.compile(r"(?:^|[\s;}>])enum\s+(?:class\s+|struct\s+)?([A-Za-z_]\w*)\s*(?::[^{};]*)?$")

    def cur():
        return "::".join(n for k, n in stack if k in ("ns", "type", "enum") and n)

    for i, c in enumerate(mask):
        if c == "{":
            h = re.sub(r"#[^\n]*", " ", mask[head:i]).strip()
            m = ns_rx.search(h)
            if m:
                stack.append(("ns", m.group(1)))
            else:
                m = en_rx.search(h)
                if m:
                    stack.append(("enum", m.group(1)))
                else:
                    m = ty_rx.search(h)
                    stack.append(("type", m.group(1)) if m else ("other", ""))
            head = i + 1
            pts.append((i + 1, cur()))
        elif c == "}":
            if stack:
                stack.pop()
            head = i + 1
            pts.append((i + 1, cur()))
        elif c == ";":
            head = i + 1
    return pts, mask


def scope_at(pts, off):
    i = bisect.bisect_right([p[0] for p in pts], off) - 1
    return pts[max(i, 0)][1]


def candidate_offsets(row, text, scope_now):
    """Offsets of the tokens in `text` that may name the row's symbol: a declaration, definition or use whose C++
    scope (the brace scope plus an `X::` qualifier) equals the row's scope."""
    old = row["old_name"]
    pts, mask = scope_index(text)
    starts = [p[0] for p in pts]
    out = []
    enum_name = ""
    if row["kind"] == "enumerator":
        m = re.match(r"enum(?: class)? (\w+)", row["evidence"])
        enum_name = m.group(1) if m else ""
    for m in re.finditer(r"(?<![A-Za-z0-9_])" + re.escape(old) + r"(?![A-Za-z0-9_])", mask):
        s = m.start()
        if mask[s - 1:s] in (".",) or mask[max(s - 2, 0):s] == "->":
            continue
        sc = pts[max(bisect.bisect_right(starts, s) - 1, 0)][1]
        q = re.search(r"((?:[A-Za-z_]\w*\s*::\s*)+)$", mask[max(s - 200, 0):s])
        fulls = {sc}
        if q:
            qual = re.sub(r"\s+", "", q.group(1)).rstrip(":").lstrip(":")
            parts = sc.split("::") if sc else []
            fulls = set()
            for i in range(len(parts) + 1):
                base = "::".join(parts[:i])
                fulls.add((base + "::" + qual) if base else qual)
        ok = scope_now in fulls
        if not ok and row["kind"] == "enumerator" and enum_name:
            ok = (scope_now + "::" + enum_name) in fulls
        if ok:
            out.append(s)
    return out


# ---------------------------------------------------------------------------------------------------------------
# Mentions clangd cannot see


def distinctive(name):
    return ("_" in name.strip("_") and len(name) >= 6) or (re.search(r"[a-z]", name) and re.search(r"[A-Z]", name) and len(name) >= 6)


def rewrite_text(text, mapping):
    """Whole-word replacement of every key by its value."""
    if not mapping:
        return text, 0
    rx = re.compile(r"(?<![A-Za-z0-9_])(?:%s)(?![A-Za-z0-9_])" % "|".join(re.escape(k) for k in sorted(mapping, key=len, reverse=True)))
    n = [0]

    def sub(m):
        n[0] += 1
        return mapping[m.group(0)]
    return rx.sub(sub, text), n[0]


def classify_mentions(text, rx, is_code_file):
    """For a source file: (code, comment, string) match positions of rx."""
    mask = cc.same_length_code_mask(text)
    nostr = None
    out = {"code": [], "comment": [], "string": []}
    if not is_code_file:
        for m in rx.finditer(text):
            out["code"].append(m.start())
        return out
    nostr = cc_mask_comments_only(text)
    for m in rx.finditer(text):
        s = m.start()
        if mask[s:s + len(m.group(0))] == m.group(0):
            out["code"].append(s)
        elif nostr[s:s + len(m.group(0))] == m.group(0):
            out["string"].append(s)
        else:
            out["comment"].append(s)
    return out


def cc_mask_comments_only(text):
    """`text` with comments blanked and string contents kept."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        two = text[i:i + 2]
        c = text[i]
        if two == "//":
            j = text.find("\n", i)
            j = n if j < 0 else j
            for k in range(i, j):
                out[k] = " "
            i = j
        elif two == "/*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if text[k] != "\n":
                    out[k] = " "
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                if text[j] == "\\":
                    j += 1
                j += 1
            i = j + 1
        else:
            i += 1
    return "".join(out)


# ---------------------------------------------------------------------------------------------------------------


def apply_text_edits(src, edits):
    """edits: list of ((l1,c1),(l2,c2),newText) in LSP positions; return the new text. Rejects overlaps."""
    spans = sorted(((src.off(*a), src.off(*b), t) for a, b, t in edits), key=lambda e: (e[0], e[1]))
    out, pos = [], 0
    for s, e, t in spans:
        if s < pos:
            raise RuntimeError("overlapping edits in %s at offset %d" % (src.rel, s))
        out.append(src.text[pos:s])
        out.append(t)
        pos = e
    out.append(src.text[pos:])
    return "".join(out)


def mention_files(old_names):
    """Whole-word search of the sources for any of the old names; returns {rel: set(old)}."""
    rx = re.compile(r"(?<![A-Za-z0-9_])(%s)(?![A-Za-z0-9_])" % "|".join(re.escape(n) for n in sorted(old_names, key=len, reverse=True)))
    found = collections.defaultdict(set)
    for rel in cc.git_files():
        if rel.endswith(cc.SOURCE_EXTS):
            try:
                t = cc.read(rel)
            except OSError:
                continue
            for m in rx.finditer(t):
                found[rel].add(m.group(1))
    return found


def find_build_dir(arg):
    d = arg or os.path.join(cc.ROOT, "engine", "build")
    if not os.path.exists(os.path.join(d, "compile_commands.json")):
        sys.exit("no compile_commands.json in %s: cmake -S engine -B %s -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON" % (d, d))
    return d


def scope_now(scope, applied):
    """The scope with its components renamed by the rows already applied in this run."""
    if not applied:
        return scope
    return "::".join(applied.get(c, c) for c in scope.split("::")) if scope else scope


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--dry-run", action="store_true")
    g.add_argument("--apply", action="store_true")
    ap.add_argument("--map", default=nm.NAMES_CSV)
    ap.add_argument("--path", action="append", default=[], help="only rows whose old_file is under this prefix")
    ap.add_argument("--kind", default="", help="comma list of kinds")
    ap.add_argument("--build-dir", help="the build directory with compile_commands.json (default engine/build)")
    ap.add_argument("--jobs", type=int, default=2, help="clangd's workers (default 2: the machine is shared)")
    ap.add_argument("--batch-size", type=int, default=0, help="rows per snapshot (default: all rows in one)")
    ap.add_argument("--mark-applied", action="store_true", help="after --apply set the rows' status to applied")
    ap.add_argument("--overrides", action="store_true", help="also rename virtual overrides (whole hierarchies)")
    ap.add_argument("--docs", choices=["report", "rewrite"], default="report")
    ap.add_argument("--comments", choices=["report", "rewrite"], default="report")
    ap.add_argument("--tools", choices=["report", "rewrite"], default="report", help="tools/, data/, CMake, shaders")
    ap.add_argument("--fallback", choices=["none", "token"], default="none")
    ap.add_argument("--keep", action="append", default=[], metavar="PREFIX",
                    help="a repo path prefix whose docs/tools/data are never rewritten (history that says what the old name was); "
                         "the facelift tools' own files (tools/cleanup_*, tools/test_cleanup_tools.py) are always kept")
    ap.add_argument("--token-only", action="store_true",
                    help="no clangd: rename every code token of the rows' old spellings (see the header)")
    ap.add_argument("--max-files", type=int, default=400, help="refuse a row mentioned in more files than this")
    ap.add_argument("--log", help="write the per-row result as JSON")
    ap.add_argument("--no-validate", action="store_true")
    ap.add_argument("--keep-clangd-log", help="file for clangd's stderr")
    a = ap.parse_args(argv)

    t0 = time.time()
    rows = nm.load_map(a.map)
    if not a.no_validate:
        errors, _ = nm.validate(rows, verbose=False)
        if errors:
            for e in errors[:30]:
                print("ERROR  " + e)
            sys.exit("the map has %d errors: fix them (cleanup_names.py validate)" % len(errors))
    kinds = set(k for k in a.kind.split(",") if k)
    todo = [r for r in rows if r["status"] == "approved" and r["new_name"] and r["new_name"] != r["old_name"]
            and r["kind"] in KIND_ORDER and (not kinds or r["kind"] in kinds)
            and (not a.path or any(nm.under(r["old_file"], p) for p in a.path))]
    skipped_over = [r for r in todo if "virtual-override" in r["evidence"] and not a.overrides]
    todo = [r for r in todo if r not in skipped_over]
    if a.token_only:  # a spelling is renamed everywhere: its other approved rows come along
        spellings = {r["old_name"] for r in todo}
        todo = [r for r in rows if r["status"] == "approved" and r["old_name"] in spellings and r["kind"] in KIND_ORDER
                and r["new_name"] and r["new_name"] != r["old_name"]]
        for sp in spellings:
            if len({r["new_name"] for r in todo if r["old_name"] == sp}) > 1:
                sys.exit("--token-only: %s has rows with different new names; give them one name or use clangd" % sp)
    todo.sort(key=lambda r: (KIND_ORDER.index(r["kind"]), r["scope"], r["old_name"]))
    print("%d approved rows to apply (%d skipped: virtual overrides, use --overrides)" % (len(todo), len(skipped_over)))
    if not todo:
        return 0
    old_names = {r["old_name"] for r in todo}
    mentions = mention_files(old_names)
    print("%d source files mention one of the old names" % len(mentions))
    build = None if a.token_only else find_build_dir(a.build_dir)
    results = []
    applied_scope = {}
    all_edits = collections.defaultdict(dict)  # rel -> {(start,end): newText}  (LSP positions, identical dedupe)
    texts = {}
    batches = [todo[i:i + a.batch_size] for i in range(0, len(todo), a.batch_size)] if a.batch_size else [todo]
    if a.token_only:
        batches = []
    clangd = None if a.token_only else Clangd(build, a.jobs, log=a.keep_clangd_log)
    try:
        for bi, batch in enumerate(batches):
            clangd.close_all()
            batch_edits = collections.defaultdict(dict)
            need = collections.OrderedDict()
            for r in batch:
                for rel, olds in mentions.items():
                    if r["old_name"] in olds:
                        need[rel] = 1
            if len(need) > a.max_files * len(batch):
                sys.exit("too many files (%d) for this batch: raise --max-files" % len(need))
            for rel in need:
                texts[rel] = Source(rel, cc.read(rel))
                clangd.open(rel, texts[rel].text)
            for r in batch:  # the twins of a declaration file are needed too
                stem = r["old_file"].rsplit(".", 1)[0]
                for ext in (".h", ".cpp", ".mm", ".hpp", ".inl"):
                    rel = stem + ext
                    if os.path.exists(os.path.join(cc.ROOT, rel)) and rel not in clangd.opened:
                        texts[rel] = Source(rel, cc.read(rel))
                        clangd.open(rel, texts[rel].text)
            clangd.wait_ready()
            for r in batch:
                res = {"row": "%s %s::%s -> %s" % (r["kind"], r["scope"], r["old_name"], r["new_name"]), "edits": {}, "problems": []}
                sc = scope_now(r["scope"], applied_scope)
                cands = []
                stem = r["old_file"].rsplit(".", 1)[0]
                for ext in (".h", ".cpp", ".mm", ".hpp", ".inl"):
                    rel = stem + ext
                    if os.path.exists(os.path.join(cc.ROOT, rel)):
                        if rel not in texts:
                            texts[rel] = Source(rel, cc.read(rel))
                        for off in candidate_offsets(r, texts[rel].text, sc):
                            cands.append((rel, off))
                if not cands:
                    res["problems"].append("declaration not found in %s and its twins (scope %s)" % (r["old_file"], sc))
                covered = collections.defaultdict(list)
                got = {}
                for rel, off in cands:
                    src = texts[rel]
                    line, col = src.lc(off)
                    if any(s <= (line, col) < e for (s, e) in covered[rel]):
                        continue
                    try:
                        we = clangd.rename(rel, line, col, r["new_name"])
                    except ClangdError as e:
                        res["problems"].append("clangd at %s:%d: %s" % (rel, line + 1, e))
                        continue
                    for uri, tes in (we or {}).get("changes", {}).items():
                        frel = os.path.relpath(os.path.realpath(uri[len("file://"):]), os.path.realpath(cc.ROOT))
                        for te in tes:
                            s = (te["range"]["start"]["line"], te["range"]["start"]["character"])
                            e = (te["range"]["end"]["line"], te["range"]["end"]["character"])
                            got.setdefault(frel, {})[(s, e)] = te["newText"]
                            covered[frel].append((s, e))
                for frel, d in got.items():
                    res["edits"][frel] = len(d)
                    for k, v in d.items():
                        old_v = batch_edits[frel].get(k)
                        if old_v is not None and old_v != v:
                            res["problems"].append("two rows edit the same token in %s" % frel)
                        batch_edits[frel][k] = v
                if not got and not res["problems"]:
                    res["problems"].append("clangd returned no edits")
                if got:
                    applied_scope[r["old_name"]] = r["new_name"] if r["kind"] in ("type", "namespace") else applied_scope.get(r["old_name"], r["old_name"])
                results.append(res)
            # the batch's edits, verified: every edited range must hold the old identifier of some row of the batch
            for frel, d in batch_edits.items():
                if frel not in texts:
                    texts[frel] = Source(frel, cc.read(frel))
                src = texts[frel]
                for (s, e), t in d.items():
                    seg = src.text[src.off(*s):src.off(*e)]
                    if not any(seg == x["old_name"] or seg.endswith("::" + x["old_name"]) for x in batch):
                        raise RuntimeError("clangd edit in %s:%d replaces %r, which is no old name of this batch" % (frel, s[0] + 1, seg))
                all_edits[frel].update(d)
            if a.apply:
                for frel, d in batch_edits.items():
                    src = texts[frel]
                    new = apply_text_edits(src, [(s, e, t) for (s, e), t in d.items()])
                    cc.write(frel, new)
                    texts[frel] = Source(frel, new)
                    mentions.setdefault(frel, set())
                mentions = mention_files(old_names) if bi + 1 < len(batches) else mentions
    finally:
        if clangd:
            clangd.stop()

    # report
    bad = 0
    per_file = collections.Counter()
    for res in results:
        total = sum(res["edits"].values())
        print("%s: %d edits in %d files%s" % (res["row"], total, len(res["edits"]), "" if not res["problems"] else "   PROBLEM: " + "; ".join(res["problems"])))
        bad += bool(res["problems"])
        for f, n in res["edits"].items():
            per_file[f] += n
    print("\nedits per file (%d files, %d edits):" % (len(per_file), sum(per_file.values())))
    for f, n in sorted(per_file.items()):
        print("  %5d  %s" % (n, f))

    # what clangd cannot see
    all_syms = nm.collect_symbols()
    count_by_old = collections.Counter(s["old_name"] for s in all_syms)
    map_by_old = collections.defaultdict(set)
    for r in rows:
        if r["new_name"] and r["status"] in (("approved",) if a.token_only else ("approved", "applied")) and r["kind"] in KIND_ORDER:
            map_by_old[r["old_name"]].add(r["new_name"])
    in_map_rows = collections.Counter(r["old_name"] for r in rows if r["new_name"] and r["kind"] in KIND_ORDER)
    census_keys = collections.defaultdict(set)
    for s in all_syms:
        census_keys[s["old_name"]].add((s["kind"], s["scope"]))
    row_keys = collections.defaultdict(set)
    for r in rows:
        if r["new_name"] and r["kind"] in KIND_ORDER:
            row_keys[r["old_name"]].add((r["kind"], r["scope"]))
    safe = {}
    for r in todo:
        o = r["old_name"]
        if len(map_by_old[o]) == 1 and distinctive(o) and (
                ({k for k, _ in census_keys[o]} <= {k for k, _ in row_keys[o]}) if a.token_only else (count_by_old[o] <= in_map_rows[o])):
            safe[o] = r["new_name"]
    if a.token_only:
        for o in sorted({r["old_name"] for r in todo} - set(safe)):
            print("NOT SAFE for a token rename (a kind of symbol with this spelling has no row, or the name is not distinctive): " + o)
    print("\nmentions clangd cannot see (%s):" % ("after the edits" if a.apply else "in the tree as it is"))
    categories = [("docs", lambda f: f.endswith(".md"), a.docs), ("tools", lambda f: f.startswith(("tools/", "data/")) or f.endswith(("CMakeLists.txt", ".cmake", ".hlsl", ".hlsli", ".sh", ".py")), a.tools)]
    rx_all = re.compile(r"(?<![A-Za-z0-9_])(%s)(?![A-Za-z0-9_])" % "|".join(re.escape(n) for n in sorted(old_names, key=len, reverse=True)))
    summary = collections.defaultdict(collections.Counter)
    rewrites = 0
    missed = 0
    edited = collections.defaultdict(set)
    if not a.apply:
        for frel, d in all_edits.items():
            for (s0, e0) in d:
                edited[frel].add(texts[frel].off(*s0))
    keep = tuple(a.keep) + ("tools/cleanup_", "tools/test_cleanup_tools.py", "docs/names.csv")
    for rel in cc.git_files():
        is_code = rel.endswith(cc.SOURCE_EXTS)
        cat = None
        if not is_code and rel.startswith(keep):
            continue
        if is_code:
            cat = "source"
        else:
            for name, pred, mode in categories:
                if pred(rel):
                    cat = name
                    break
        if cat is None:
            continue
        try:
            t = cc.read(rel)
        except OSError:
            continue
        hits = classify_mentions(t, rx_all, is_code)
        if not any(hits.values()):
            continue
        rewrite_these = {}
        for kind, offs in hits.items():
            for s in offs:
                m = rx_all.match(t, s)
                if kind == "code" and is_code and s in edited.get(rel, ()):
                    continue  # a dry run: clangd will edit this one
                where = ("source-" + kind) if is_code else cat
                if where == "source-code" and a.token_only and m.group(1) in safe:
                    where = "source-code-token"
                elif where == "source-code":
                    unique = count_by_old[m.group(1)] <= in_map_rows[m.group(1)]
                    where = "source-code-MISSED" if unique else "source-code-same-spelling"
                    missed += unique
                summary[where][rel] += 1
                if (cat == "docs" and a.docs == "rewrite") or (cat == "tools" and a.tools == "rewrite") or \
                        (is_code and kind == "comment" and a.comments == "rewrite") or \
                        (is_code and kind == "code" and a.apply and (a.fallback == "token" or a.token_only)):
                    if m.group(1) in safe:
                        rewrite_these[s] = m.group(1)
        if rewrite_these and a.apply:
            out, pos = [], 0
            for s in sorted(rewrite_these):
                o = rewrite_these[s]
                out.append(t[pos:s])
                out.append(safe[o])
                pos = s + len(o)
            out.append(t[pos:])
            cc.write(rel, "".join(out))
            rewrites += len(rewrite_these)
    for where in sorted(summary):
        files = summary[where]
        tag = {"source-code-MISSED": "code clangd missed (the name is unique: a macro, a generated header, a file outside the database?)",
               "source-code-token": "code tokens renamed by spelling (--token-only)",
               "source-code-same-spelling": "code of OTHER symbols with the same spelling (not in the map: left alone)",
               "source-comment": "comments", "source-string": "string literals (never rewritten)"}.get(where, where)
        print("  %-60s %5d mentions in %d files" % (tag, sum(files.values()), len(files)))
        for f, n in sorted(files.items(), key=lambda x: -x[1])[:6]:
            print("      %5d  %s" % (n, f))
    if rewrites:
        print("%d unambiguous mentions rewritten (%d names are safe to rewrite: distinctive and unambiguous)" % (rewrites, len(safe)))
    if a.apply and a.mark_applied and not bad:
        done = {(r["kind"], r["scope"], r["old_name"], r["old_file"]) for r in todo}
        for r in rows:
            if (r["kind"], r["scope"], r["old_name"], r["old_file"]) in done:
                r["status"] = "applied"
        nm.save_map(rows, a.map)
        print("%d rows marked applied" % len(done))
    if a.log:
        with open(a.log, "w") as f:
            json.dump({"results": results, "files": per_file}, f, indent=1)
    print("\n%s in %.0f s; %d rows, %d with problems, %d identifiers clangd missed" % ("applied" if a.apply else "dry run", time.time() - t0, len(results), bad, missed))
    return 1 if (bad or missed) else 0


if __name__ == "__main__":
    sys.exit(main())
