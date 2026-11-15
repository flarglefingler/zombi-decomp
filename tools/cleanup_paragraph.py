#!/usr/bin/env python3
"""Paragraphing: blank lines (and one comment move) by safe, deterministic rules; no code token ever changes.

The facelift's wave 1b (docs/after-finishing/cleanup-plan.md, section 12). The rules are separate passes, each one
switchable (`--rules`), each one testable (tools/test_cleanup_tools.py), each one applied as its own commit:

  trailing      a code line whose trailing `//` comment makes it longer than 120 columns (the code alone fits): the
                comment moves to its own line above, at the code's indent (clang-format would wrap the code instead)
  comment       a blank line before a comment block that directly follows a finished statement at the same or a
                deeper indent (not the first line of a block, not after a label or `case`, not before a `}`)
  decls         a blank line between a run of 3 or more local declarations and the first statement after it
  after-block   a blank line after the closing `}` of a statement-level block (if, for, while, switch, try, lambda)
                when the next line is another statement at the same indent (not else, catch, `}`, do-while)
  before-jump   a blank line before `return`, `break`, `continue` or `throw` that follows 4 or more lines of the same
                block with no blank line between
  members       a blank line after a function (or class) definition's closing `}` when the next member or function
                follows at once, and before `public:`/`private:`/`protected:` sections
  split         a run of more than 25 consecutive non-blank lines in a function body is cut at the statement boundary
                nearest its middle (only meant for what the other rules leave over)

What is never touched: preprocessor lines and macro bodies (`\\` continuations), the inside of string literals, raw
strings and block comments, braced initializer lists and tables (data written as code), anything between
`// clang-format off` and `// clang-format on`, and files that carry `// clang-format off` in their first 40 lines (the
generated ones). A blank line is only ever put between two lines that are both code or comment, never between a comment
and the code it describes. A pass checks itself: the stripped, sorted lines of the file are the same before and after
(blank lines are not lines; `trailing` compares code and comment parts), and the file's brace structure still balances.

    tools/cleanup_paragraph.py --rules comment,decls --stat            counts per rule, nothing written
    tools/cleanup_paragraph.py --rules comment --apply                 write the files
    tools/cleanup_paragraph.py --rules comment --sample 30 --seed 1    30 random spots with context, nothing written
    tools/cleanup_paragraph.py --rules split --list-runs               the runs of 40+ lines that remain
    tools/cleanup_paragraph.py --apply engine/src/lyn/mot/shapes/box.cpp   named files only (default: engine/src)
"""
import argparse
import os
import random
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_measure as cm  # noqa: E402

RULES = ["trailing", "comment", "decls", "after-block", "before-jump", "members", "split"]
EXTS = (".h", ".cpp", ".mm", ".hpp", ".inl")
COLUMN_LIMIT = 120
SPLIT_RUN = 25

RX_SPECIAL = re.compile(r"""["'/\n]""")
RX_EVENT = re.compile(r"[{}()\[\];]")
RX_ACCESS = re.compile(r"^(?:public|private|protected)\s*:$")
RX_JUMP = re.compile(r"^(?:return|break|continue|throw)\b")
RX_CLOSE_ONLY = re.compile(r"^\}[\s)\];]*$")
RX_DECL = re.compile(
    r"""^(?:(?:const|constexpr|static|volatile|mutable|thread_local|register|inline)\s+)*
        (?!(?:return|delete|throw|goto|else|case|default|new|using|typedef|co_return|co_await|break|continue|do|if|for|
             while|switch|namespace|template|struct\s+\w+\s*\{|class\s+\w+\s*\{|enum\s+\w+\s*\{)\b)
        (?:
            auto\s*&{0,2}\s*\[
          |
            (?:[A-Za-z_]\w*(?:<[^;(){}]*>)?(?:::[A-Za-z_]\w*(?:<[^;(){}]*>)?)*(?:\s*\*+|\s*&{1,2})?\s+)+
            \(?\s*[*&]*\s*[A-Za-z_]\w*\s*(?:\[[^\]]*\]\s*)*(?:=|\{|\(|;|,|\[)
        )""", re.X)
RX_CONTROL_HEAD = re.compile(r"^(?:\}\s*)?(?:else\s+if|else|if|for|while|switch|catch|try|do)\b")
RX_ELSEISH = re.compile(r"^(?:else\b|catch\b|while\b|\}|\)|\.|->|&&|\|\||\?|:|,|=)")
RX_LABEL = re.compile(r"^(?:case\b|default\s*:|\w+\s*:(?!:))")


# ----------------------------------------------------------------------------------------------------------------
# lexing: masks, comment columns, multi-line literals, preprocessor lines


def lex(text):
    """Return (lines, masks, comment_col, multi_start). masks[i] is lines[i] with comments and the contents of
    string and character literals replaced by spaces; comment_col[i] is the column where a `//` comment starts (or
    None); multi_start[i] says line i begins inside a block comment, a raw string or a continued line comment."""
    n = len(text)
    out = list(text)
    comment_start = {}
    multi_lines = set()
    i = 0
    line_no = 0
    line_start = 0
    while i < n:
        m0 = RX_SPECIAL.search(text, i)
        if m0 is None:
            break
        i = m0.start()
        c = text[i]
        if c == "\n":
            line_no += 1
            line_start = i + 1
            i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            j = n if j < 0 else j
            comment_start.setdefault(line_no, i - line_start)
            while j < n and text[j - 1] == "\\":  # a continued line comment
                multi_lines.add(line_no + 1)
                line_no += 1
                k = text.find("\n", j + 1)
                line_start = j + 1
                j = n if k < 0 else k
            for k in range(i, j):
                out[k] = " "
            i = j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if text[k] == "\n":
                    line_no += 1
                    line_start = k + 1
                    multi_lines.add(line_no)
                else:
                    out[k] = " "
            i = j
        elif c == '"' or c == "'":
            if c == "'" and i > 0 and text[i - 1] in "0123456789abcdefABCDEF" and i + 1 < n and text[i + 1].isalnum():
                i += 1  # a digit separator
                continue
            if c == '"' and i > 0 and text[i - 1] == "R":
                m = re.match(r'"([^(\s]{0,16})\(', text[i:i + 24])
                if m:
                    end = text.find(")" + m.group(1) + '"', i)
                    j = n if end < 0 else end + len(m.group(1)) + 2
                    for k in range(i + 1, j - 1):
                        if text[k] == "\n":
                            line_no += 1
                            line_start = k + 1
                            multi_lines.add(line_no)
                        else:
                            out[k] = " "
                    i = j
                    continue
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                if text[j] == "\\":
                    j += 1
                j += 1
            for k in range(i + 1, min(j, n)):
                if text[k] != "\n":
                    out[k] = " "
            i = j + 1
        else:
            i += 1  # a lone slash
    lines = text.split("\n")
    masks = "".join(out).split("\n")
    count = len(lines)
    return lines, masks, [comment_start.get(k) for k in range(count)], [k in multi_lines for k in range(count)]


class Frame:
    __slots__ = ("kind", "sub", "prefix", "par")

    def __init__(self, kind, sub, prefix, par):
        self.kind, self.sub, self.prefix, self.par = kind, sub, prefix, par


RX_FUNC_TAIL = re.compile(
    r"\)\s*(?:(?:const|noexcept(?:\([^)]*\))?|override|final|volatile|mutable|&&?|->\s*[\w:<>,\s*&]+?)\s*)*$")
RX_TYPE_HEAD = re.compile(r"\b(?:class|struct|union|enum)\b")


def classify(prefix, stack, par):
    """The kind of the brace that opens after `prefix`: ns, type, func, block, lambda, init or unknown."""
    p = " ".join(prefix.split())
    parent = stack[-1].kind if stack else "file"
    if parent in ("init", "unknown"):
        return "init", ""
    p = re.sub(r"^(?:(?:public|private|protected)\s*:\s*)+", "", p)
    if re.match(r"^(?:inline\s+)?namespace\b", p) or re.match(r'^extern\s+"\s*"', p):
        return "ns", ""
    if par > 0:
        if re.search(r"(\]|\)|\bmutable|\bnoexcept|->\s*[\w:<>,\s*&]+)$", p):
            return "lambda", ""
        return "init", ""
    in_stmt = parent in ("func", "block", "lambda")
    if RX_TYPE_HEAD.search(p) and "(" not in p and "=" not in p:
        return "type", ""
    if p.endswith(("=", ",", "(", "[", "?", "return")) or p.endswith(("&&", "||")):
        return "init", ""
    if in_stmt:
        m = RX_CONTROL_HEAD.match(p)
        if m:
            return "block", m.group(0).replace("}", "").strip().split()[0]
        if p == "":
            return "block", "plain"
        if p.endswith(":"):
            return "block", "label"
        if p.endswith("]") or ("[" in p and p.endswith(")")):
            return "lambda", ""
        if p.endswith(")"):
            return "block", "macro"
        if p.endswith("}") or re.search(r"[\w>]$", p):
            return "init", ""
        return "unknown", ""
    if RX_FUNC_TAIL.search(p):
        return "func", ""
    if p.endswith("}"):
        return "func", ""
    if p == "":
        return "unknown", ""
    if "(" in p and re.search(r"\w$", p):
        return "init", ""  # a brace in a constructor's initializer list
    if re.search(r"[\w>\]]$", p):
        return "init", ""
    return "unknown", ""


class Scan:
    """Everything the rules ask about a file's lines."""

    def __init__(self, text):
        self.text = text
        self.lines, self.masks, self.comment_col, self.multi = lex(text)
        n = len(self.lines)
        self.n = n
        self.indent = [len(l) - len(l.lstrip(" ")) for l in self.lines]
        self.pp = [False] * n
        for k in range(n):
            s = self.lines[k].lstrip()
            if not self.multi[k] and (s.startswith("#") or (k > 0 and self.pp[k - 1] and self.lines[k - 1].endswith("\\"))):
                self.pp[k] = True
        self.blank = [not l.strip() for l in self.lines]
        # a comment-only line: it starts a comment (not a continuation) and the code part is empty
        self.comment_only = [
            (not self.multi[k]) and not self.masks[k].strip() and self.lines[k].lstrip().startswith(("//", "/*"))
            for k in range(n)]
        self.off = [False] * n
        off = False
        for k in range(n):
            s = self.lines[k].strip()
            if s.startswith("//") and "clang-format off" in s:
                off = True
            self.off[k] = off
            if s.startswith("//") and "clang-format on" in s:
                off = False
        self.generated = any("clang-format off" in l for l in self.lines[:40])
        self._braces()

    def _braces(self):
        n = self.n
        self.stack_kinds = [()] * n  # kinds of the open braces at the start of the line
        self.par_start = [0] * n
        self.closed = [None] * n  # the Frame closed by a `}` that starts the line
        stack = []
        par = 0
        prefix = ""
        self.balanced = True
        for k in range(n):
            self.stack_kinds[k] = tuple(f.kind for f in stack)
            self.par_start[k] = par
            if self.pp[k]:
                continue
            ml = self.masks[k]
            lead = len(ml) - len(ml.lstrip())
            pos = 0
            for m in RX_EVENT.finditer(ml):
                ch = m.group()
                prefix += ml[pos:m.start()]
                pos = m.end()
                if ch in "([":
                    par += 1
                    prefix += ch
                elif ch in ")]":
                    par = max(par - 1, 0)
                    prefix += ch
                elif ch == ";":
                    if par == 0:
                        prefix = ""
                    else:
                        prefix += ch
                elif ch == "{":
                    kind, sub = classify(prefix, stack, par)
                    stack.append(Frame(kind, sub, prefix[-600:], par))
                    par = 0
                    prefix = ""
                else:  # }
                    if not stack:
                        self.balanced = False
                        prefix = ""
                        continue
                    fr = stack.pop()
                    if m.start() == lead and self.closed[k] is None:
                        self.closed[k] = fr
                    par = fr.par
                    if fr.kind in ("init", "lambda") or fr.par > 0:
                        prefix = fr.prefix + "{}"
                    else:
                        prefix = ""
            prefix = (prefix + ml[pos:] + " ")[-600:]
        if stack:
            self.balanced = False

    # -- per-line questions the rules ask ---------------------------------------------------------------------------

    def ctx(self, k):
        kinds = self.stack_kinds[k]
        return kinds[-1] if kinds else "file"

    def code(self, k):
        return self.masks[k].strip()

    def legal(self, k):
        """May a blank line be inserted between lines k-1 and k?"""
        if k < 1 or k >= self.n or self.generated or not self.balanced:
            return False
        if self.blank[k] or self.blank[k - 1]:
            return False
        if self.pp[k] or self.pp[k - 1] or self.multi[k] or self.off[k] or self.off[k - 1]:
            return False
        if self.lines[k - 1].endswith("\\") or self.par_start[k] != 0:
            return False
        if self.ctx(k) in ("init", "unknown"):
            return False
        return True

    def stmt_ctx(self, k):
        return self.ctx(k) in ("func", "block", "lambda")

    def prev_code(self, k):
        """Index of the nearest earlier line that has code (skipping comments and blanks), or None."""
        j = k - 1
        while j >= 0 and (self.blank[j] or self.comment_only[j] or self.multi[j] or self.pp[j]):
            j -= 1
        return j if j >= 0 else None

    def starts_statement(self, k):
        if self.par_start[k] != 0 or self.pp[k]:
            return False
        j = self.prev_code(k)
        if j is None:
            return True
        return self.code(j).endswith((";", "{", "}", ":"))


# ----------------------------------------------------------------------------------------------------------------
# the rules: each returns a set of line numbers k meaning "a blank line goes before line k"


def rule_comment(sc):
    found = set()
    for k in range(1, sc.n):
        if not sc.comment_only[k] or sc.comment_only[k - 1] or sc.multi[k]:
            continue
        s = sc.lines[k].strip()
        if "clang-format" in s:
            continue
        if not sc.legal(k) or sc.comment_only[k - 1]:
            continue
        if sc.ctx(k) not in ("func", "block", "lambda", "type", "ns", "file"):
            continue
        prev = sc.code(k - 1)
        if not prev.endswith((";", "}")) or sc.indent[k] > sc.indent[k - 1]:
            continue
        # the end of the comment block, and what follows it: a comment that ends a block is about what is above it
        e = k
        while e + 1 < sc.n and (sc.comment_only[e + 1] or sc.multi[e + 1]):
            e += 1
        nxt = e + 1
        if nxt >= sc.n or sc.blank[nxt] or sc.pp[nxt]:
            continue
        if sc.code(nxt).startswith(("}", "else", "catch")):
            continue
        found.add(k)
    return found


def decl_units(sc):
    """Statement units that start a line: (first, last) line indexes, with whether the first line looks like a local
    declaration."""
    units = []
    k = 0
    while k < sc.n:
        if sc.blank[k] or sc.comment_only[k] or sc.pp[k] or sc.multi[k]:
            k += 1
            continue
        start = k
        if not sc.starts_statement(k) or not sc.stmt_ctx(k):
            k += 1
            continue
        end = k
        while end + 1 < sc.n and not sc.code(end).endswith((";", "{", "}", ":")) and not sc.blank[end + 1]:
            end += 1
        units.append((start, end))
        k = end + 1
    return units


def rule_decls(sc):
    found = set()
    units = decl_units(sc)
    i = 0
    while i < len(units):
        a, b = units[i]
        if not (RX_DECL.match(sc.code(a)) and sc.code(b).endswith(";") and not sc.code(a).startswith(("}",))):
            i += 1
            continue
        # a run of declarations at one indent, in one block, with no blank line between them
        j = i
        run_lines = 0
        while j < len(units):
            a2, b2 = units[j]
            if not (RX_DECL.match(sc.code(a2)) and sc.code(b2).endswith(";")) or sc.indent[a2] != sc.indent[a]:
                break
            if j > i and any(sc.blank[x] for x in range(units[j - 1][1] + 1, a2)):
                break
            if sc.stack_kinds[a2] != sc.stack_kinds[a]:
                break
            run_lines += b2 - a2 + 1
            j += 1
        if run_lines >= 3 and j - i >= 1:
            last = units[j - 1][1]
            k = last + 1
            if k < sc.n and not sc.blank[k]:
                # the first non-declaration: a comment block or a statement of the same block
                if sc.comment_only[k]:
                    if sc.legal(k):
                        found.add(k)
                elif sc.legal(k) and sc.indent[k] == sc.indent[a] and sc.stack_kinds[k] == sc.stack_kinds[a]:
                    c = sc.code(k)
                    if not RX_ELSEISH.match(c) and not RX_LABEL.match(c) and not c.startswith("}"):
                        found.add(k)
        i = max(j, i + 1)
    return found


def rule_after_block(sc):
    found = set()
    for k in range(sc.n - 1):
        fr = sc.closed[k]
        if fr is None or fr.kind not in ("block", "lambda") or fr.sub in ("label",):
            continue
        if not RX_CLOSE_ONLY.match(sc.code(k)):
            continue
        j = k + 1
        if not sc.legal(j) or sc.indent[j] != sc.indent[k] or not sc.stmt_ctx(j):
            continue
        c = sc.code(j) if not sc.comment_only[j] else "//"
        if RX_ELSEISH.match(c) or RX_LABEL.match(c) or c.startswith("}"):
            continue
        if sc.comment_only[j]:
            e = j
            while e + 1 < sc.n and (sc.comment_only[e + 1] or sc.multi[e + 1]):
                e += 1
            if e + 1 >= sc.n or sc.blank[e + 1] or sc.code(e + 1).startswith(("}", "else", "catch")):
                continue
        elif not sc.starts_statement(j):
            continue
        found.add(j)
    return found


def rule_before_jump(sc):
    found = set()
    for k in range(1, sc.n):
        if sc.blank[k] or sc.pp[k] or sc.multi[k] or sc.comment_only[k]:
            continue
        if not RX_JUMP.match(sc.code(k)) or not sc.stmt_ctx(k) or sc.par_start[k] != 0:
            continue
        top = k
        while top - 1 >= 0 and sc.comment_only[top - 1]:
            top -= 1  # a comment directly above the jump belongs to it
        if top == 0 or sc.multi[top - 1]:
            continue
        # count the lines of this block above, up to a blank line or the line that opens the block
        count = 0
        j = top - 1
        depth = len(sc.stack_kinds[k])
        while j >= 0:
            if sc.blank[j] or sc.pp[j]:
                break
            if not sc.comment_only[j] and not sc.multi[j] and (sc.indent[j] < sc.indent[k]
                                                                or len(sc.stack_kinds[j]) < depth):
                break  # the line that opens the block (a condition that runs over several lines is outside it)
            count += 1
            j -= 1
        if count < 4 or not sc.legal(top) or sc.comment_only[top - 1]:
            continue
        if sc.indent[top - 1] < sc.indent[k] or not sc.code(top - 1).endswith((";", "}")):
            continue
        found.add(top)
    return found


def rule_members(sc):
    found = set()
    for k in range(sc.n - 1):
        fr = sc.closed[k]
        if fr is not None and fr.kind in ("func", "type") and RX_CLOSE_ONLY.match(sc.code(k)):
            j = k + 1
            if sc.legal(j) and sc.indent[j] == sc.indent[k]:
                c = sc.code(j) if not sc.comment_only[j] else "//"
                if not c.startswith(("}", "else")) and not c.startswith(")"):
                    if fr.kind == "func" or sc.code(k).startswith("};"):
                        found.add(j)
        if (RX_ACCESS.match(sc.code(k)) and k > 0 and sc.legal(k) and not sc.comment_only[k - 1]
                and not sc.code(k - 1).endswith("{")):
            found.add(k)
    return found


def rule_split(sc, run_min=SPLIT_RUN):
    found = set()
    k = 0
    while k < sc.n:
        if sc.blank[k]:
            k += 1
            continue
        a = k
        while k + 1 < sc.n and not sc.blank[k + 1]:
            k += 1
        b = k
        k += 1
        if b - a + 1 > run_min:
            _split_run(sc, a, b, run_min, found)
    return found


def _split_run(sc, a, b, run_min, found):
    if b - a + 1 <= run_min:
        return
    if any(sc.pp[x] or sc.multi[x] or sc.off[x] for x in range(a, b + 1)):
        return
    body = [x for x in range(a, b + 1) if sc.stmt_ctx(x) and not sc.comment_only[x]
            and not sc.code(x).startswith(("}", "else", "case", "default"))]
    if not body:
        return
    depth = min(len(sc.stack_kinds[x]) for x in body)
    shallow = min(sc.indent[x] for x in body if len(sc.stack_kinds[x]) == depth)
    best = None
    for margin in (8, 5, 3):
        cands = []
        for x in range(a + margin, b - margin + 1):
            nx = x + 1
            if not sc.legal(nx) or sc.indent[nx] != shallow or sc.indent[x] < shallow:
                continue
            if not sc.stmt_ctx(nx) or len(sc.stack_kinds[nx]) != depth:
                continue
            ends = sc.code(x) if not sc.comment_only[x] else ""
            if not ends.endswith((";", "}")) or not (sc.starts_statement(nx) or sc.comment_only[nx]):
                continue
            c = sc.code(nx) if not sc.comment_only[nx] else "//"
            if RX_ELSEISH.match(c) or RX_LABEL.match(c) or c.startswith("}"):
                continue
            # a comment block that is part of the next statement: cut above it, never inside
            if sc.comment_only[x]:
                continue
            score = abs((x - a) - (b - x))
            w1 = re.match(r"\s*([\w.>\-\[\]]+?)\s*(?:=|\(|\.|->|\[)", sc.lines[x])
            w2 = re.match(r"\s*([\w.>\-\[\]]+?)\s*(?:=|\(|\.|->|\[)", sc.lines[nx])
            if sc.code(x).startswith("}"):
                score -= 4
            if w1 and w2 and w1.group(1).split(".")[0] != w2.group(1).split(".")[0]:
                score -= 3
            cands.append((score, nx))
        if cands:
            best = min(cands)[1]
            break
    if best is None:
        return
    found.add(best)
    _split_run(sc, a, best - 1, run_min, found)
    _split_run(sc, best, b, run_min, found)


def rule_trailing(sc):
    """Lines (as a dict k -> (indent, code, comment)) whose trailing comment overflows the limit."""
    found = {}
    if sc.generated or not sc.balanced:
        return found
    for k in range(1, sc.n):
        col = sc.comment_col[k]
        line = sc.lines[k]
        if col is None or len(line) <= COLUMN_LIMIT or sc.pp[k] or sc.multi[k] or sc.off[k]:
            continue
        code = line[:col].rstrip()
        if not code.strip() or len(code) > COLUMN_LIMIT or sc.par_start[k] != 0:
            continue
        if sc.ctx(k) in ("init", "unknown") or sc.lines[k - 1].endswith("\\"):
            continue
        c = sc.code(k)
        if not c.endswith((";", "{", "}", ",")) or c.startswith(("}", "else")) or c.count("(") != c.count(")"):
            continue
        if c.endswith(",") and sc.ctx(k) != "type":
            continue
        if k + 1 < sc.n and sc.comment_only[k + 1] and sc.indent[k + 1] > sc.indent[k]:
            continue  # the comment goes on over the next line, aligned to it
        prev = "" if sc.comment_only[k - 1] or sc.blank[k - 1] else sc.code(k - 1)
        if RX_CONTROL_HEAD.match(prev) and not prev.endswith(("{", ";")):
            continue
        found[k] = (sc.indent[k], code, line[col:].rstrip())
    return found


BLANK_RULES = {
    "comment": rule_comment,
    "decls": rule_decls,
    "after-block": rule_after_block,
    "before-jump": rule_before_jump,
    "members": rule_members,
    "split": rule_split,
}


def apply_rule(text, rule):
    """Return (new_text, [line numbers (in the new text, 0-based) of the added blank lines or changed lines])."""
    sc = Scan(text)
    if sc.generated or not sc.balanced:
        return text, []
    lines = list(sc.lines)
    touched = []
    if rule == "trailing":
        moves = rule_trailing(sc)
        out = []
        for k, line in enumerate(lines):
            if k in moves:
                ind, code, comment = moves[k]
                touched.append(len(out))
                out.append(" " * ind + comment)
                out.append(code)
            else:
                out.append(line)
        return "\n".join(out), touched
    points = BLANK_RULES[rule](sc)
    if not points:
        return text, []
    out = []
    for k, line in enumerate(lines):
        if k in points:
            touched.append(len(out))
            out.append("")
        out.append(line)
    return "\n".join(out), touched


def signature(text, rule):
    """What must not change: the sorted stripped non-blank lines (for `trailing`: code and comment parts apart)."""
    if rule == "trailing":
        sc = Scan(text)
        items = []
        for k, line in enumerate(sc.lines):
            col = sc.comment_col[k]
            if col is not None and line[:col].strip() and not sc.multi[k]:
                items.append(line[:col].strip())
                items.append(line[col:].strip())
            elif line.strip():
                items.append(line.strip())
        return sorted(items)
    return sorted(l.strip() for l in text.split("\n") if l.strip())


def paragraph(text, rules):
    """Apply the rules in the order given; returns (text, {rule: count})."""
    counts = {}
    for rule in rules:
        new, touched = apply_rule(text, rule)
        if new != text:
            assert signature(new, rule) == signature(text, rule), "the %s pass changed more than blank lines" % rule
            assert Scan(new).balanced, "the %s pass unbalanced the braces" % rule
        counts[rule] = len(touched)
        text = new
    return text, counts


# ----------------------------------------------------------------------------------------------------------------


def source_files(paths):
    if paths:
        for p in paths:
            if os.path.isdir(p):
                for dirpath, _d, files in os.walk(p):
                    for f in sorted(files):
                        if f.endswith(EXTS):
                            yield os.path.join(dirpath, f)
            else:
                yield p
        return
    for dirpath, _d, files in os.walk(cm.SRC):
        for f in sorted(files):
            if f.endswith(EXTS):
                yield os.path.join(dirpath, f)


def context(lines, k, before=3, after=4):
    a, b = max(0, k - before), min(len(lines), k + after + 1)
    return "\n".join("%s %5d  %s" % ("+" if i == k else " ", i + 1, lines[i]) for i in range(a, b))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--rules", default=",".join(RULES), help="comma list, in this order (default: all)")
    ap.add_argument("--apply", action="store_true", help="write the files")
    ap.add_argument("--stat", action="store_true", help="counts per rule (the default when nothing else is asked)")
    ap.add_argument("--sample", type=int, default=0, help="print N random changed spots with context")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--list-runs", action="store_true", help="list the runs of N+ non-blank lines left after the rules")
    ap.add_argument("--run-min", type=int, default=40)
    args = ap.parse_args()
    rules = [r for r in args.rules.split(",") if r]
    for r in rules:
        if r not in RULES:
            sys.exit("unknown rule %s (known: %s)" % (r, ", ".join(RULES)))
    totals = {r: 0 for r in rules}
    files_changed = 0
    spots = []
    skipped = []
    for path in source_files(args.paths):
        with open(path, encoding="utf-8", errors="surrogateescape") as f:
            text = f.read()
        sc = Scan(text)
        if sc.generated:
            continue
        if not sc.balanced:
            skipped.append(path)
            continue
        new = text
        file_spots = []
        for rule in rules:
            before = new
            new, touched = apply_rule(before, rule)
            if new != before:
                assert signature(new, rule) == signature(before, rule), "%s: the %s pass changed more than blank lines" % (path, rule)
                assert Scan(new).balanced, "%s: the %s pass unbalanced the braces" % (path, rule)
            totals[rule] += len(touched)
            if args.sample:
                nl = new.split("\n")
                file_spots += [(rule, path, nl, k) for k in touched]
        if args.list_runs:
            lines = new.split("\n")
            a = None
            for k, l in enumerate(lines + [""]):
                if l.strip():
                    a = k if a is None else a
                elif a is not None:
                    if k - a >= args.run_min:
                        print("%4d  %s:%d-%d" % (k - a, os.path.relpath(path, cm.SRC), a + 1, k))
                    a = None
        spots += file_spots
        if new != text:
            files_changed += 1
            if args.apply:
                with open(path, "w", encoding="utf-8", errors="surrogateescape") as f:
                    f.write(new)
    if args.sample:
        random.Random(args.seed).shuffle(spots)
        for rule, path, nl, k in spots[:args.sample]:
            print("---- %s  %s" % (rule, os.path.relpath(path, cm.ROOT)))
            print(context(nl, k))
    if not args.list_runs:
        print("rules %s: %s; %d files %s" % (",".join(rules), ", ".join("%s %d" % (r, totals[r]) for r in rules),
                                             files_changed, "written" if args.apply else "would change"))
    if skipped:
        print("skipped (unbalanced braces: %d): %s" % (len(skipped), ", ".join(skipped[:5])), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
