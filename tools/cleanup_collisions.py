#!/usr/bin/env python3
"""Find the collisions of a rename before the full build: every translation unit through `clang -fsyntax-only`.

    tools/cleanup_collisions.py                 every translation unit of the compile database under engine/src
    tools/cleanup_collisions.py --only rabbids/gpe      only the files whose path contains the text
    tools/cleanup_collisions.py --jobs 2        translation units at a time (default 2: the machine is shared)

A rename can go wrong in four ways that the object fingerprint or the build finds late, after a rebuild of everything
(minutes), and that this finds in one syntax-only pass without an error limit:

  - an error: the new name already exists where the old one was used (a base class `Ray` that is the class's own name,
    a member that hides a free function of the same name, a local that shadows a method);
  - `-Wsuggest-override` and `-Winconsistent-missing-override`: an existing method of the new name now overrides a
    virtual function it did not override before (wave 2a: a manager's own `update` silently became the AI slot `update`);
  - `-Woverloaded-virtual`: a method now hides a virtual function of a base class;
  - `-Winfinite-recursion`: a slot that called a same-named helper now calls itself.

It prints each distinct finding once (file, line, message) and the count on stderr; exit 1 when there is any.
Needs the compile database (engine/build/compile_commands.json); builds nothing and writes nothing.
"""
import argparse
import concurrent.futures as cf
import json
import os
import re
import shlex
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402

EXTRA = ["-fsyntax-only", "-ferror-limit=0", "-O0", "-Wsuggest-override", "-Woverloaded-virtual",
         "-Winconsistent-missing-override", "-Winfinite-recursion"]
KEEP = re.compile(r"-W(suggest-override|overloaded-virtual|inconsistent-missing-override|infinite-recursion)")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build-dir", default=os.path.join(cc.ROOT, "engine", "build"))
    ap.add_argument("--only", default="", help="only files whose path contains this text")
    ap.add_argument("--jobs", type=int, default=2)
    a = ap.parse_args(argv)
    cmds = json.load(open(os.path.join(a.build_dir, "compile_commands.json")))
    todo = []
    for c in cmds:
        if "/engine/src/" not in c["file"] or (a.only and a.only not in c["file"]):
            continue
        out, skip = [], 0
        for arg in shlex.split(c["command"]):
            if skip:
                skip -= 1
            elif arg in ("-o", "-MF", "-MT", "-MQ"):
                skip = 1
            elif arg not in ("-c", "-MD", "-MMD"):
                out.append(arg)
        todo.append((out + EXTRA, c["directory"]))

    def run(t):
        return subprocess.run(t[0], cwd=t[1], capture_output=True, text=True).stderr

    seen = set()
    with cf.ThreadPoolExecutor(a.jobs) as ex:
        for err in ex.map(run, todo):
            for line in err.split("\n"):
                m = re.search(r"(/engine/(?:src|build)/[^:]+):(\d+):\d+: (error|warning): (.*)", line)
                if not m or (m.group(3) == "warning" and not KEEP.search(line)):
                    continue
                path = m.group(1).replace("/engine/build/gamecode_include/", "/engine/src/").split("/engine/")[-1]
                key = (path, m.group(2), m.group(4)[:150])
                if key not in seen:
                    seen.add(key)
                    print("%s:%s: %s" % key)
    print("%d distinct findings in %d translation units" % (len(seen), len(todo)), file=sys.stderr)
    return 1 if seen else 0


if __name__ == "__main__":
    sys.exit(main())
