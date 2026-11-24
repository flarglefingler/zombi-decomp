#!/usr/bin/env python3
"""Gives every plain log site (LOG_INFO / LOG_WARN / LOG_ERROR) the module of its folder (wave 8b-2).

    tools/assign_log_modules.py            write the module into each site that has none (idempotent)
    tools/assign_log_modules.py --check    list the sites a run would change; exit 1 when there are any
    tools/assign_log_modules.py --table    print the folder-to-module table and the sites each row holds

The rule (docs/after-finishing/wave8-logging-parity.md, 3.2 item 6): a site's module is the one the table below gives its
file's path, the longest matching prefix winning, and a path with no row keeps the host module, which is what a site
without a module already is: those sites are not edited. The table follows the tags LyN's folders already write
(`logCoded("K3D", ...)` in LyN/K3D...), the one place a module is obvious. No text changes: the module is inserted as the
first argument, `LOG_INFO(Gear::Module::K3D, "fmt", ...)`, and tools/format.sh re-wraps the line.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "engine", "src")

# path prefix (relative to engine/src) -> Module enumerator (Gear/Logging/Module.h). Longest prefix wins; none: Host.
TABLE = [
    # LyN's modules: the folder's own tag
    ("LyN/Actions/", "Actions"),
    ("LyN/AiNative/", "AiNative"),
    ("LyN/BigFile/", "BigFile"),
    ("LyN/Bink/", "Bink"),
    ("LyN/CollisionObject/", "CollisionObject"),
    ("LyN/EdgeAnimation/", "EdgeAnimation"),
    ("LyN/Events/", "Events"),
    ("LyN/FIRe/", "Fire"),
    ("LyN/K3D/", "K3D"),
    ("LyN/Motion/", "Motion"),
    ("LyN/MotionLibrary/", "Motion"),
    ("LyN/NavigationModifier/", "Pilot"),
    ("LyN/Particles/", "Particles"),
    ("LyN/Pilot/", "Pilot"),
    ("LyN/SaveGame/", "SaveGame"),
    ("LyN/Script/", "Script"),
    ("LyN/Skeleton/", "Skeleton"),
    ("LyN/Sound/", "Sound"),
    ("LyN/Tables/", "Tables"),
    ("LyN/Texts/", "Texts"),
    ("LyN/World/", "World"),
    ("LyN/Zones/", "Zones"),
    # the gamecode
    ("Rabbids/", "Rabbids"),
    # the host: a file or a tool whose lines are about one LyN module's thing
    ("Host/Platform/MacOS/Audio.cpp", "Sound"),
    ("Host/Tools/Fire/", "Fire"),
    ("Host/Tools/Physics/", "Motion"),
]
# Not edited whatever the table says: the layer itself and the check that tests it
SKIP = ("Gear/Logging/", "Host/Tools/Dump/LogSinksCheck.cpp")

SITE = re.compile(r"\bLOG_(INFO|WARN|ERROR)\(")
HAS_MODULE = re.compile(r"\s*(?:::)?Gear::Module::|\s*Module::")


def moduleOf(rel):
    best = None
    for prefix, module in TABLE:
        if rel.startswith(prefix) and (best is None or len(prefix) > len(best[0])):
            best = (prefix, module)
    return best[1] if best else None


def files():
    for directory, _, names in os.walk(SRC):
        for name in sorted(names):
            if name.endswith((".cpp", ".h", ".mm")):
                path = os.path.join(directory, name)
                rel = os.path.relpath(path, SRC)
                if not rel.startswith(SKIP):
                    yield path, rel


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else ""
    counts = {}
    changed = []
    for path, rel in sorted(files()):
        text = open(path, encoding="utf-8").read()
        module = moduleOf(rel)
        out = []
        last = 0
        for m in SITE.finditer(text):
            counts.setdefault(module or "Host", []).append(rel)
            if module is None or HAS_MODULE.match(text, m.end()):
                continue
            line = text.count("\n", 0, m.start()) + 1
            changed.append("%s:%d %s" % (rel, line, module))
            out.append(text[last:m.end()])
            out.append("Gear::Module::%s, " % module)
            last = m.end()
        if out and mode != "--check" and mode != "--table":
            out.append(text[last:])
            open(path, "w", encoding="utf-8").write("".join(out))
    if mode == "--table":
        for prefix, module in TABLE:
            n = sum(1 for rel in counts.get(module, []) if moduleOf(rel) == module and rel.startswith(prefix))
            print("%-40s %-16s %d" % (prefix, module, n))
        print("%-40s %-16s %d" % ("(every other path)", "Host", len(counts.get("Host", []))))
        return 0
    for line in changed:
        print(("would change " if mode == "--check" else "set ") + line)
    print("%d sites %s" % (len(changed), "to change" if mode == "--check" else "set"))
    return 1 if (mode == "--check" and changed) else 0


if __name__ == "__main__":
    sys.exit(main())
