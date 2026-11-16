#!/usr/bin/env python3
"""Judge a DIFFERS of the object fingerprint: compile one translation unit from an older commit and from this tree to
assembly and compare the instructions with every symbol name masked.

    tools/cleanup_asm_compare.py engine/src/rabbids/hud/hud.cpp --base cf7df63f
    tools/cleanup_asm_compare.py FILE... [--base REV] [--show 20]

tools/cleanup_fingerprint.py hashes each function with the structural hash of its callees; for a few functions the
hash of a callee chain depends on the order in which the (renamed) names are visited, and the tool reports DIFFERS
although the code is the same. This compiles FILE twice with the compile database's own flags (REV's tree is made with
`git archive` into a temporary folder; its gamecode include folder is rebuilt from links), turns every mangled symbol
into `SYM` and white space into one blank, and prints the number of differing lines: 0 is identical. What is left
when it is not 0 is shown (RTTI name strings and the names of local constants differ by design).

Compiles with -O2 as the build does; nothing is written outside a temporary folder. Needs the compile database.
"""
import argparse
import difflib
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402


def normalise(text):
    out = []
    for line in text.split("\n"):
        line = re.sub(r"\b_?_Z[A-Za-z0-9_]+", "SYM", line)
        line = re.sub(r"\bltmp\d+|\bLCPI\d+_\d+|\bLBB\d+_\d+|\bl_\.str\.?\d*|\bLJTI\d+_\d+", "L", line)
        out.append(re.sub(r"\s+", " ", line).strip())
    return out


def compile_to_asm(command, directory, out_path):
    args, skip = [], 0
    for a in shlex.split(command):
        if skip:
            skip -= 1
        elif a in ("-o", "-MF", "-MT", "-MQ"):
            skip = 1
        elif a not in ("-c", "-MD", "-MMD", "-g"):
            args.append(a)
    args += ["-S", "-g0", "-o", out_path]
    p = subprocess.run(args, cwd=directory, capture_output=True, text=True)
    if p.returncode != 0:
        raise RuntimeError("compile failed: %s" % p.stderr[-800:])
    return open(out_path).read()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--base", default="HEAD", help="the commit to compare with (default HEAD)")
    ap.add_argument("--build-dir", default=os.path.join(cc.ROOT, "engine", "build"))
    ap.add_argument("--show", type=int, default=12, help="differing lines to show per file")
    a = ap.parse_args(argv)
    cmds = {os.path.relpath(c["file"], cc.ROOT): c for c in json.load(open(os.path.join(a.build_dir, "compile_commands.json")))}
    bad = 0
    with tempfile.TemporaryDirectory(prefix="zd_asm_") as tmp:
        subprocess.run("git archive %s engine/src | tar -x -C %s" % (shlex.quote(a.base), shlex.quote(tmp)), shell=True,
                       cwd=cc.ROOT, check=True)
        inc = os.path.join(tmp, "engine", "build", "gamecode_include")
        os.makedirs(inc)
        for d in ("abi", "gear", "rabbids"):
            os.symlink(os.path.join(tmp, "engine", "src", d), os.path.join(inc, d))
        for f in a.files:
            c = cmds.get(f)
            if not c:
                print("%s: not in the compile database" % f)
                bad += 1
                continue
            old_cmd = c["command"].replace(cc.ROOT + "/engine/build/gamecode_include", inc).replace(cc.ROOT + "/engine/src", os.path.join(tmp, "engine", "src"))
            new_asm = compile_to_asm(c["command"], c["directory"], os.path.join(tmp, "new.s"))
            old_asm = compile_to_asm(old_cmd, c["directory"], os.path.join(tmp, "old.s"))
            diff = list(difflib.unified_diff(normalise(old_asm), normalise(new_asm), lineterm="", n=1))
            print("%s: %d differing lines" % (f, len([d for d in diff if d[:1] in "+-" and d[:3] not in ("+++", "---")])))
            for d in diff[:a.show]:
                print("    " + d)
            bad += bool(diff)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
