#!/usr/bin/env python3
"""Check one translation unit against the build, without ninja: its syntax, or its object code against the old object.

The readability rewrite of wave 4 (docs/after-finishing/rewrite-brief.md) must not change what the compiler makes of a
file. This is the check a person (or an agent) runs after each edit, on the files they changed:

    tools/cleanup_tucheck.py --syntax FILE.cpp ...    the compiler's errors and warnings, nothing written (-fsyntax-only)
    tools/cleanup_tucheck.py FILE.cpp ...             compile FILE with the build's flags into a temporary folder and
                                                      compare it with the object the build holds for it

The second form fingerprints both objects with tools/cleanup_fingerprint.py (every function's instructions with all names
masked: a renamed local, a named constant, a line break or a comment changes nothing) and prints `IDENTICAL`, or the
functions by name that differ: CHANGED (same name, other code), DISAPPEARED, APPEARED. A function cut into steps shows as
CHANGED (the whole) and APPEARED (its steps, unless the compiler inlined them: then only CHANGED): expected, and the only
thing allowed. A CHANGED function can also be a callee-order artefact of the fingerprint (it hashes a function with the
hashes of the functions it calls, and a function cut in another place moves the offsets after it): judge the list with
`tools/cleanup_asm_compare.py FILE --base HEAD --merged-from FILE`, which says per function whether the assembly differs.

The baseline is the object that `--build-dir` (default engine/build) holds for the file: nobody may rebuild it while the
edits are checked (build once before you start, and again only when you have finished). A header is checked through
the .cpp files that include it. Needs the build's compile_commands.json.
"""
import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402
import cleanup_fingerprint as fp  # noqa: E402


def command_args(entry, drop_file=True):
    """The compile command without its output, dependency files and -c."""
    args, skip = [], 0
    for a in shlex.split(entry["command"]):
        if skip:
            skip -= 1
        elif a in ("-o", "-MF", "-MT", "-MQ"):
            skip = 1
        elif a in ("-c", "-MD", "-MMD"):
            pass
        elif drop_file and a == entry["file"]:
            pass
        else:
            args.append(a)
    return args


def object_path(entry):
    parts = shlex.split(entry["command"])
    return os.path.join(entry["directory"], parts[parts.index("-o") + 1])


def syntax(entry, path):
    args = command_args(entry, drop_file=False)
    args = [a for a in args if a != "-g"]
    args.insert(1, "-fsyntax-only")
    p = subprocess.run(args, cwd=entry["directory"], capture_output=True, text=True)
    out = p.stderr.strip()
    print("%s: %s" % (path, "ok" if p.returncode == 0 and not out else ("ERRORS" if p.returncode else "warnings")))
    if out:
        print(out[-3000:])
    return p.returncode == 0


def compare(entry, path):
    base = object_path(entry)
    if not os.path.exists(base):
        print("%s: no baseline object %s (build first)" % (path, base))
        return False
    tmp = tempfile.mkdtemp(prefix="tucheck_")
    try:
        for side in ("old", "new"):
            os.makedirs(os.path.join(tmp, side, "CMakeFiles", "t.dir"))
        shutil.copy(base, os.path.join(tmp, "old", "CMakeFiles", "t.dir", "x.o"))
        new_obj = os.path.join(tmp, "new", "CMakeFiles", "t.dir", "x.o")
        args = command_args(entry) + ["-o", new_obj, "-c", entry["file"]]
        p = subprocess.run(args, cwd=entry["directory"], capture_output=True, text=True)
        if p.returncode:
            print("%s: COMPILE ERROR\n%s" % (path, p.stderr[-2500:]))
            return False
        snaps = [{"tus": fp.snapshot(os.path.join(tmp, side), 1, False, "", progress=False)} for side in ("old", "new")]
        lines, ok = fp.compare_by_function(snaps[0], snaps[1], (), ())
        print("%s: %s" % (path, "IDENTICAL" if ok else "LISTED"))
        if not ok:
            print("\n".join("  " + l for l in lines if l.split(" ")[0] in ("CHANGED", "DISAPPEARED", "APPEARED")))
        return ok
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+", help="repo-relative .cpp or .mm files")
    ap.add_argument("--syntax", action="store_true", help="only the compiler's errors and warnings")
    ap.add_argument("--build-dir", default=os.path.join(cc.ROOT, "engine", "build"))
    a = ap.parse_args(argv)
    db = {os.path.relpath(e["file"], cc.ROOT): e for e in json.load(open(os.path.join(a.build_dir, "compile_commands.json")))}
    good = True
    for f in a.files:
        entry = db.get(f)
        if not entry:
            print("%s: not in the compile database (a header? check a .cpp that includes it)" % f)
            good = False
            continue
        good = (syntax(entry, f) if a.syntax else compare(entry, f)) and good
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
