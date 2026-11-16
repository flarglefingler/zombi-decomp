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

Merged translation units (waves 4 and 5): `--merged-from OLD...` compiles the old files of a merge (paths in REV's tree,
with the flags of FILE's compile command: one target, one set of flags) and FILE from this tree, cuts the assembly into
functions (`.cfi_startproc` to `.cfi_endproc`), masks every symbol and every local label number, and compares the
functions by their mangled name (a merge renames nothing): the report lists the functions that differ, with their
differing lines, the ones only on one side, and the number that are equal. `--only TEXT` keeps the functions whose name
contains TEXT. This is the judge of `cleanup_fingerprint.py compare --by-function`'s CHANGED list: a function that was
inlined differently shows here as differing lines, a callee-hash artefact as none.

    tools/cleanup_asm_compare.py engine/src/Rabbids/Behaviours/Behaviour.cpp --base HEAD~1 \\
        --merged-from engine/src/Rabbids/Behaviours/BehaviourTable.cpp engine/src/Rabbids/Behaviours/Zombies/ZombieBehaviourTable.cpp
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


LOCAL_LABEL = re.compile(r"\b(?:[lL]tmp\d+|[lL]CPI\d+_\d+|[lL]BB\d+_\d+|[lL]JTI\d+_\d+|l_\.str\.?\d*|l_constinit(?:\.\d+)?|l_\.(?:ref|memset_pattern)\.?\d*|Lfunc_(?:end|begin)\d+|Lloh\d+|Lexception\d+|GCC_except_table\d+)")


def normalise(text):
    out = []
    for line in text.split("\n"):
        line = re.sub(r"\b_?_Z[A-Za-z0-9_]+", "SYM", line)
        line = LOCAL_LABEL.sub("L", line)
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


def split_functions(text):
    """{label: [normalised body lines]} of the assembly `text`: a function is the label before `.cfi_startproc` and the
    lines up to `.cfi_endproc`; symbols are `SYM`, local labels are numbered by first appearance within the function."""
    out = {}
    lines = text.split("\n")
    i = 0
    label = None
    while i < len(lines):
        line = lines[i]
        m = re.match(r"^(_[^\s:]+):", line)
        if m:
            label = m.group(1)
        if line.strip() == ".cfi_startproc" and label:
            body = []
            i += 1
            while i < len(lines) and lines[i].strip() != ".cfi_endproc":
                body.append(re.sub(r";.*$", "", lines[i]))
                i += 1
            ids = {}

            def local(m):
                return "L%d" % ids.setdefault(m.group(0), len(ids) + 1)
            norm = []
            for b in body:
                b = re.sub(r"\b_?_Z[A-Za-z0-9_]+", "SYM", b)
                b = LOCAL_LABEL.sub(local, b)
                b = re.sub(r"\s+", " ", b).strip()
                if b and not b.startswith((".loh", ".file", ".loc")):
                    norm.append(b)
            out[label] = norm
            label = None
        i += 1
    return out


def merged(a, cmds):
    f = a.files[0]
    c = cmds.get(f)
    if not c:
        print("%s: not in the compile database" % f)
        return 1
    with tempfile.TemporaryDirectory(prefix="zd_asm_") as tmp:
        subprocess.run("git archive %s engine/src | tar -x -C %s" % (shlex.quote(a.base), shlex.quote(tmp)), shell=True,
                       cwd=cc.ROOT, check=True)
        inc = os.path.join(tmp, "engine", "build", "gamecode_include")
        os.makedirs(inc)
        for d in ("Abi", "Gear", "Rabbids"):
            os.symlink(os.path.join(tmp, "engine", "src", d), os.path.join(inc, d))
        bdir = os.path.normpath(os.path.join(c["directory"]))
        gcinc = os.path.join(bdir, "gamecode_include")
        new_asm = split_functions(compile_to_asm(c["command"], c["directory"], os.path.join(tmp, "new.s")))
        old_asm = {}
        import cleanup_merge as cmerge
        flagged = cmerge.flagged_sources(cc.run(["git", "show", "%s:engine/CMakeLists.txt" % a.base]))
        for k, old in enumerate(a.merged_from):
            cmd = c["command"].replace(gcinc, inc).replace(cc.ROOT + "/engine/src", os.path.join(tmp, "engine", "src"))
            cmd = cmd.replace(os.path.join(tmp, "engine", "src", f[len("engine/src/"):]), os.path.join(tmp, old))
            # each old file is compiled with the options it had then (`-ffp-contract=off` for the arithmetic files)
            cmd = cmd.replace(" -ffp-contract=off", "")
            if "-ffp-contract=off" in flagged.get(old[len("engine/"):], ""):
                cmd = cmd.replace(" -c ", " -ffp-contract=off -c ", 1)
            if os.path.join(tmp, old) not in cmd:
                print("%s: the old file's path is not in the command" % old)
                return 1
            for label, body in split_functions(compile_to_asm(cmd, c["directory"], os.path.join(tmp, "old%d.s" % k))).items():
                old_asm[label] = body
        keys = [k for k in sorted(set(new_asm) | set(old_asm)) if a.only in k]
        equal, differ = 0, []
        for k in keys:
            if k in new_asm and k in old_asm:
                if new_asm[k] == old_asm[k]:
                    equal += 1
                else:
                    differ.append(k)
        print("%s: %d functions equal, %d differ, %d only before, %d only after"
              % (f, equal, len(differ), len([k for k in keys if k not in new_asm]), len([k for k in keys if k not in old_asm])))
        for k in keys:
            if k not in new_asm:
                print("  only before  " + k)
            elif k not in old_asm:
                print("  only after   " + k)
        for k in differ:
            diff = list(difflib.unified_diff(old_asm[k], new_asm[k], lineterm="", n=0))
            changed = [d for d in diff if d[:1] in "+-" and d[:3] not in ("+++", "---")]
            print("  DIFFERS  %s: %d differing lines" % (k, len(changed)))
            for d in changed[:a.show]:
                print("      " + d)
        return 1 if differ or any(k not in new_asm or k not in old_asm for k in keys) else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--base", default="HEAD", help="the commit to compare with (default HEAD)")
    ap.add_argument("--build-dir", default=os.path.join(cc.ROOT, "engine", "build"))
    ap.add_argument("--show", type=int, default=12, help="differing lines to show per file")
    ap.add_argument("--merged-from", nargs="+", default=[], metavar="OLD", help="the old files of a merge into FILE (see above)")
    ap.add_argument("--only", default="", help="with --merged-from: only functions whose symbol contains this text")
    a = ap.parse_args(argv)
    cmds = {os.path.relpath(c["file"], cc.ROOT): c for c in json.load(open(os.path.join(a.build_dir, "compile_commands.json")))}
    if a.merged_from:
        return merged(a, cmds)
    bad = 0
    with tempfile.TemporaryDirectory(prefix="zd_asm_") as tmp:
        subprocess.run("git archive %s engine/src | tar -x -C %s" % (shlex.quote(a.base), shlex.quote(tmp)), shell=True,
                       cwd=cc.ROOT, check=True)
        inc = os.path.join(tmp, "engine", "build", "gamecode_include")
        os.makedirs(inc)
        for d in ("Abi", "Gear", "Rabbids"):
            os.symlink(os.path.join(tmp, "engine", "src", d), os.path.join(inc, d))
        for f in a.files:
            c = cmds.get(f)
            if not c:
                print("%s: not in the compile database" % f)
                bad += 1
                continue
            old_cmd = c["command"].replace(os.path.join(os.path.normpath(c["directory"]), "gamecode_include"), inc).replace(cc.ROOT + "/engine/src", os.path.join(tmp, "engine", "src"))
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
