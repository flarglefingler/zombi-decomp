#!/usr/bin/env python3
"""Shared helpers of the facelift tools (docs/after-finishing/cleanup-plan.md, section 7; docs/after-finishing/facelift-tools.md).

Not a command. It holds what the rename map, the rename applier, the file mover, the fingerprint, the doc checker and
the output-contract tool all need: the repository root, the list of tracked files, C++ identifier tokens that skip
comments and strings, the C++ keyword set, the reserved names (the game's registered classes, the regress case names,
the `ZD_*` environment variables), and the one place that decides what a path mention looks like.

Read-only except for the functions that are named `write_*`.
"""
import csv
import os
import re
import subprocess
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TOOLS)
import cleanup_measure as cm  # noqa: E402

ROOT = cm.ROOT
SRC = cm.SRC
SOURCE_EXTS = (".h", ".hpp", ".cpp", ".mm", ".m", ".inl", ".c")
CPP_KEYWORDS = set(cm.KEYWORDS) | set(
    """char8_t char16_t char32_t co_await co_return co_yield concept requires import module wchar_t xor xor_eq
    not not_eq or_eq and_eq bitand bitor compl NULL nullptr_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t
    uint64_t size_t main""".split())
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def run(cmd, cwd=None, check=True, input=None):
    """Run a command, return its stdout; raise with the stderr when it fails and `check` is set."""
    p = subprocess.run(cmd, cwd=cwd or ROOT, text=True, capture_output=True, input=input, errors="replace")
    if check and p.returncode != 0:
        raise RuntimeError("%s failed (%d): %s" % (" ".join(cmd), p.returncode, p.stderr.strip()[-2000:]))
    return p.stdout


def git_files(root=None):
    """Tracked files (repo-relative, '/' separated), plus untracked, not ignored ones."""
    root = root or ROOT
    out = run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=root)
    return sorted(f for f in out.split("\0") if f and os.path.exists(os.path.join(root, f)))


def read(path, root=None):
    with open(os.path.join(root or ROOT, path), encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()  # newline="": a file's own line endings (CRLF) survive a read and a write


def write(path, text, root=None):
    with open(os.path.join(root or ROOT, path), "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(text)


def code_tokens(text):
    """Yield (offset, identifier) for every identifier in `text` that is code: not in a comment, string or
    character literal. Offsets index the original text."""
    mask = same_length_code_mask(text)
    for m in IDENT.finditer(mask):
        yield m.start(), m.group(0)


def same_length_code_mask(text):
    """`text` with comments, string and character literal contents replaced by spaces (newlines and length kept)."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        two = text[i:i + 2]
        if two == "//":
            j = text.find("\n", i)
            j = n if j < 0 else j
            while text[j - 1:j] == "\\" and j < n:  # a continued line comment
                k = text.find("\n", j + 1)
                j = n if k < 0 else k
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
        elif c == '"' or c == "'":
            # a C++14 digit separator (1'000) is not a character literal
            if c == "'" and i > 0 and (text[i - 1].isalnum()) and i + 1 < n and text[i + 1].isalnum() and text[i - 1] in "0123456789abcdefABCDEF":
                i += 1
                continue
            raw = c == '"' and i > 0 and text[i - 1] == "R"
            if raw:
                m = re.match(r'"([^(\s]{0,16})\(', text[i:])
                if m:
                    end = text.find(")" + m.group(1) + '"', i)
                    j = n if end < 0 else end + len(m.group(1)) + 2
                    for k in range(i + 1, j - 1):
                        if text[k] != "\n":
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
            i += 1
    return "".join(out)


def split_words(name):
    """'zd_HumanPuppetFPS' -> ['zd', 'Human', 'Puppet', 'FPS']; 'm_speedRatio' -> ['m', 'speed', 'Ratio']."""
    parts = []
    for chunk in name.strip("_").split("_"):
        parts += re.findall(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+|[0-9]+", chunk)
    return parts


def regress_case_names():
    """The case names of tools/regress.sh (render and text cases: the first field of each quoted entry)."""
    names = set()
    p = os.path.join(ROOT, "tools", "regress.sh")
    if os.path.exists(p):
        with open(p, errors="replace") as f:
            for line in f:
                m = re.match(r'^\s*"([A-Za-z0-9_]+)\|', line)
                if m:
                    names.add(m.group(1))
    return names


def zd_env_names():
    """Every `ZD_*` name that appears as a string or word in the tools, the scripts, the sources and the docs:
    they are environment variable names (the plan, section 10: frozen), so no rename may produce or consume one."""
    names = set()
    rx = re.compile(r"\bZD_[A-Z][A-Z0-9_]*\b")
    for rel in git_files():
        if rel.endswith(SOURCE_EXTS + (".py", ".sh", ".md", ".cmake", ".txt", ".csv")) or rel.endswith("CMakeLists.txt"):
            try:
                names.update(rx.findall(read(rel)))
            except OSError:
                pass
    return names


def abi_native_names():
    """The AI function table's names (data/abi_map.csv): the game's own, exact spelling."""
    names = set()
    p = os.path.join(ROOT, "data", "abi_map.csv")
    if os.path.exists(p):
        with open(p) as f:
            for line in f.read().split("\n")[1:]:
                if line:
                    names.add(line.split(",")[1])
    return names


def load_csv(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def write_csv(path, fieldnames, rows):
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames, lineterminator="\n")
        w.writeheader()
        w.writerows(rows)


def word_regex(name):
    """A regex that matches `name` as a whole C++ identifier (not part of a longer one)."""
    return re.compile(r"(?<![A-Za-z0-9_])" + re.escape(name) + r"(?![A-Za-z0-9_])")
