#!/usr/bin/env python3
"""Names and structure of the PS4 build of ZOMBI, read in place (docs/after-finishing/ps4-names.md).

    tools/ps4/ps4_names.py survey [--ps4-dir D] [--windows-dir D]    the counts of the document, per file and category
    tools/ps4/ps4_names.py csv [--out FILE] [...]                     docs/after-finishing/ps4-names.csv (stdout without --out)
    tools/ps4/ps4_names.py logs [...]                                 the coded log lines of the eboot, as table rows

The files (`eboot.bin`, `Rabbids.orbis.f.prx`) are the user's own and git-ignored: they are read where they lie and never
copied; this script prints names and short evidence strings only (no byte dump, no slice of the binaries is kept).
The Windows build (`ZOMBI.exe`, `AInative/bin/dll/Rabbids.win32.f.dll`, `AIFunctionsMapping.txt`) is read the same way to
tell which PS4 names are already known (column `in_windows`). Defaults: `references/ZOMBIPS4`,
`references/app_339230/depot_339231` of the main checkout (`--ps4-dir` / `--windows-dir` elsewhere).

How a string is found: the SELF's executable segment holds code followed by the read-only data; the string pool is the
dense part of it (64 KiB blocks with at least 10,000 bytes of printable runs of 6 or more characters, first to last), and a
string is a run of 4 or more printable bytes, as `strings` does. Strings are kept in pool (link) order: a name's neighbours
are the other names of its source file.
"""
import argparse
import collections
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ps4_self import PS4File  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
MAIN_CHECKOUT = ROOT.split("/.claude/worktrees/")[0]  # a worktree has no references/: the main checkout does
FIELDS = ["kind", "name", "source", "evidence", "maps_to", "in_windows"]

PRINTABLE_RUN = re.compile(rb"[\x20-\x7e\t]{4,}")
DENSE_RUN = re.compile(rb"[\x20-\x7e]{6,}")

# LyN module tag (as the natives spell it) -> the folder of ours that mirrors it
MODULE_FOLDER = {
    "ACT": "act", "ANI": "ani", "BIG": "big", "CAM": "cam", "COB": "cob", "DYN": "dyn", "EVE": "eve", "FIR": "fire",
    "FIRE": "fire", "IO": "io", "K3D": "k3d", "MTH": "mth", "NAV": "nav", "NET": "net", "OBJ": "obj", "SCR": "scr",
    "SKL": "skl", "SND": "snd", "SNF": "snd", "SNK": "snd", "SNL": "snd", "STR": "str", "TBL": "tbl", "TXT": "txt",
    "WOR": "wor", "ZDE": "zde", "MOTION": "motion", "PPF": "pilot", "ViD": "bink", "LIG": "k3d", "VIS": "k3d",
    "PAR": "k3d", "GBV": "k3d", "VP": "k3d"}
NAMESPACE_FOLDER = {
    "savegame": "savegame", "bootEnvironment": "boot_environment", "navigation": "navigation", "physics": "physics",
    "reflx": "reflx", "ai": "ai", "FIRe": "fire", "bink": "bink", "snl": "snd", "snf": "snd", "snk": "snd", "slib": "snd",
    "big": "big", "io": "io", "mth": "mth", "Pilot": "pilot", "CameraTracker": "cam"}
LYN_FOLDER = {  # the old module folder names (this study speaks of them) to the folders of wave 2c (target-structure.md 4)
    "act": "Actions", "ai": "AiNative", "ani": "Animation", "big": "BigFile", "bink": "Bink", "boot_environment":
    "BootEnvironment", "cam": "Camera", "cob": "CollisionObject", "crt": "CRuntime", "dyn": "Dynamics", "edgeanim":
    "EdgeAnimation", "eve": "Events", "fire": "FIRe", "io": "Input", "k3d": "K3D", "lyn": "UserManager", "mot":
    "MotionLibrary", "motion": "Motion", "mth": "Math", "nav": "NavigationModifier", "navigation": "Navigation",
    "net": "NodeNetwork", "obj": "Objects", "physics": "Physics", "pilot": "Pilot", "rdp": "RenderParams", "reflx":
    "Reflection", "res": "Resource", "savegame": "SaveGame", "scr": "Script", "skl": "Skeleton", "snd": "Sound",
    "str": "Strings", "tbl": "Tables", "time": "Time", "txt": "Texts", "vfx": "Particles", "wor": "World", "zde":
    "Zones"}
LYN_NAMESPACES = {  # the namespaces whose strings are LyN's own (the rest, rendezvous/ubiservices/Toolkit/Np, is not)
    "savegame", "bootEnvironment", "navigation", "physics", "reflx", "ai", "FIRe", "bink", "snl", "snf", "snk", "slib",
    "aidll", "big", "io", "mth", "Pilot", "CameraTracker", "dominapse", "vip", "expo", "worldquery", "loading",
    "gamenet", "leaderboard", "session", "textProjector", "presence", "user", "award", "platform", "TeXTs", "cfg",
    "blackboard", "lynutils", "Drive", "NOT", "error", "com", "loa", "DiskAccess", "task", "rendezvous", "SLib", "Gear"}
ZLIB_TEXTS = {  # third-party text that sits in the LyN part of the pool (zlib's inflate messages)
    "incorrect header check", "unknown compression method", "invalid window size", "unknown header flags set",
    "header crc mismatch", "invalid block type", "invalid stored block lengths", "too many length or distance symbols",
    "invalid code lengths set", "invalid bit length repeat", "invalid literal/lengths set", "invalid distances set",
    "incorrect data check", "incorrect length check", "need dictionary", "stream end", "file error", "data error",
    "insufficient memory", "buffer error", "incompatible version", "invalid distance too far back",
    "invalid distance code", "invalid literal/length code", "1.2.1"}
LOG_LINE = re.compile(r"\[([A-Za-z0-9_ ]{2,12})\] ?([A-Z]{3})([0-9]{3,5}): ?(.*)")


# ---------------------------------------------------------------------------------------------------------------
# Reading the strings

class Pool:
    """The strings of one PS4 file: (file offset, virtual address, text, NUL-terminated?) in pool order."""

    def __init__(self, path):
        self.pf = PS4File(path)
        self.strings = []
        self.region = None
        for ph in self.pf.phdrs:
            if ph["type"] != 1 or not ph["flags"] & 1:  # the executable LOAD segment
                continue
            base = self.pf.seg_file_off(ph)
            seg = self.pf.data[base:base + ph["filesz"]]
            block = 1 << 16
            density = collections.Counter()
            for m in DENSE_RUN.finditer(seg):
                density[m.start() // block] += len(m.group(0))
            dense = sorted(k for k, v in density.items() if v >= 10000)
            if not dense:
                continue
            lo, hi = dense[0] * block, (dense[-1] + 1) * block
            self.region = (ph["vaddr"] + lo, ph["vaddr"] + hi)
            for m in PRINTABLE_RUN.finditer(seg, lo, hi):
                self.strings.append((base + m.start(), ph["vaddr"] + m.start(), m.group(0).decode("latin1"),
                                     seg[m.end():m.end() + 1] == b"\0"))

    def texts(self):
        return [s[2] for s in self.strings]


def read_windows(wdir):
    """The bytes of the Windows build's files: strings already known there are not new."""
    blobs = []
    for rel in ("ZOMBI.exe", "AInative/bin/dll/Rabbids.win32.f.dll", "AIFunctionsMapping.txt"):
        p = os.path.join(wdir, rel)
        if os.path.exists(p):
            with open(p, "rb") as f:
                blobs.append(f.read())
    return blobs


def known_in_windows(text, blobs):
    b = text.encode("latin1")
    return any(b in blob for blob in blobs)


def load_abi():
    with open(os.path.join(ROOT, "data", "abi_map.csv")) as f:
        return {r["name"]: int(r["index"]) for r in csv.DictReader(f)}


def load_interfaces():
    with open(os.path.join(ROOT, "data", "dll_interfaces.csv")) as f:
        return {r["interface"] for r in csv.DictReader(f)}


def repo_text():
    """The text of the repository's docs, sources, data tables and tools (to tell which names are already used)."""
    parts = []
    for top in ("docs", "engine/src", "data", "tools"):
        for dirpath, _, files in os.walk(os.path.join(ROOT, top)):
            for name in files:
                if name.startswith(("ps4-names", "lyn-log-codes")) or dirpath.endswith("tools/ps4"):
                    continue  # this study itself does not count as a use
                if name.endswith((".md", ".h", ".cpp", ".mm", ".inl", ".csv", ".py", ".txt", ".json")):
                    with open(os.path.join(dirpath, name), errors="replace") as f:
                        parts.append(f.read())
    return "\n".join(parts)


def folder(name):
    new = LYN_FOLDER.get(name)
    return "engine/src/LyN/" + new if new and os.path.isdir(os.path.join(ROOT, "engine", "src", "LyN", new)) else ""


# ---------------------------------------------------------------------------------------------------------------
# Classification (the LyN part of the pool only; third-party names are counted, not listed)

def source_paths(texts):
    """Every source path in an assert or a log line: [(path, owner)] with owner lyn/edge/ubiservices/bink/sony/other."""
    seen = collections.OrderedDict()
    for t in texts:
        m = re.search(r"[A-Za-z]:[\\/]\S*?\.(?:cpp|hpp|inl|cc|h|c|mm)\b", t)
        if not m:
            continue
        p = m.group(0)
        q = p.replace("\\", "/")
        if "/LyN/Contrib/" in q or "/LyN/Extern/VideoPlayer/" in q:
            owner = "lyn"
        elif "/Extern/EDGE/" in q:
            owner = "edge"
        elif "/Extern/UbiServices/" in q:
            owner = "ubiservices"
        elif "/bink/" in q.lower():
            owner = "bink"
        elif "/sdk/target/" in q:
            owner = "sony"
        else:
            owner = "other"
        seen.setdefault(p, owner)
    return list(seen.items())


def coded_logs(texts):
    out = []
    for t in texts:
        m = LOG_LINE.search(t)
        if m:
            out.append((m.group(1), m.group(2), m.group(3), m.group(4)))
    return out


def lyn_region(pool):
    """File-offset bounds of the LyN-owned part of the pool: the first shader file name to the end of the native table."""
    names = [(o, t) for o, _, t, _ in pool.strings]
    lo = next((o for o, t in names if t.endswith(".fx")), 0)
    hi = max((o for o, t in names if t.startswith(("MOTION_", "DBG_", "OBJ_"))), default=0) + 64
    return lo, hi


def classify(pool, abi, interfaces, blobs):
    """The curated rows of the eboot."""
    rows = []
    lo, hi = lyn_region(pool)
    inside = [(o, v, t) for o, v, t, _ in pool.strings if lo <= o < hi]
    by_text = {t: (o, v) for o, v, t in inside}

    def add(kind, name, o, v, evidence="", maps_to="", windows=None):
        w = known_in_windows(name, blobs) if windows is None else windows
        rows.append({"kind": kind, "name": name, "source": "ps4-eboot",
                     "evidence": ("eboot+0x%x (va 0x%x)" % (o, v)) + (": " + evidence if evidence else ""),
                     "maps_to": maps_to, "in_windows": "yes" if w else "no"})

    # source paths: the LyN-owned ones, one row each; the third-party roots are counted in the survey
    for o, v, t, _ in pool.strings:
        for p, owner in source_paths([t]):
            if owner == "lyn":
                add("source-path", p, o, v, "assert/log string", "docs/after-finishing/ps4-names.md")
    # coded log lines
    for o, v, t, _ in pool.strings:
        m = LOG_LINE.search(t)
        if m:
            tag = m.group(1)
            add("log-code", "[%s]%s%s" % (tag, m.group(2), m.group(3)), o, v, m.group(4)[:80],
                "docs/after-finishing/lyn-log-codes.md")
    # the engine's object types, with the label that follows them in the pool
    texts = [t for _, _, t in inside]
    for i, (o, v, t) in enumerate(inside):
        if t.startswith("ViD_ENGTYPE_"):
            label = ""
            if i + 1 < len(inside) and not inside[i + 1][2].startswith("ViD_ENGTYPE_"):
                label = "followed by '%s'" % inside[i + 1][2][:40]
            add("engine-type", t, o, v, label, "")
    # interfaces and implementations of the engine's services
    for o, v, t in inside:
        m = re.fullmatch(r"([A-Za-z_]+)::([A-Za-z_:]*(?:Interface|Implementation)|Interface|Implementation)", t)
        if m and m.group(1) in LYN_NAMESPACES:
            maps = ""
            if t in interfaces:
                maps = "data/dll_interfaces.csv"
            elif m.group(1) in NAMESPACE_FOLDER:
                maps = folder(NAMESPACE_FOLDER[m.group(1)])
            add("interface", t, o, v, "", maps)
    # the other LyN-namespaced names (state machines, tasks, services)
    for o, v, t in inside:
        m = re.fullmatch(r"([A-Za-z_]+)::([A-Za-z_][A-Za-z0-9_:]*)", t)
        if m and m.group(1) in LYN_NAMESPACES and not re.search(r"(Interface|Implementation)$", t):
            add("class", t, o, v, "", folder(NAMESPACE_FOLDER.get(m.group(1), "")) if m.group(1) in NAMESPACE_FOLDER else "")
    # launch options and engine config keys: the strings between known anchors
    def span(first, last):
        a, b = by_text.get(first), by_text.get(last)
        return [(o, v, t) for o, v, t in inside if a and b and a[0] <= o <= b[0]]
    for o, v, t in span("checkfpsmem", "nopopup"):
        if re.fullmatch(r"[A-Za-z][A-Za-z0-9]{2,}", t):
            add("launch-option", t, o, v, "", "docs/formats/engine_options.md")
    for o, v, t in span("SCR_AISeemsToLoopNodeNb", "FIR_LogVerbosityLevel") + span("SND_Rolloff", "SND_AutoSwitchCurveKey"):
        if re.fullmatch(r"[A-Z][A-Za-z0-9]+_[A-Za-z0-9_\[\]%]+", t):
            add("config-key", t, o, v, "", folder(MODULE_FOLDER.get(t.split("_")[0], "")))
    # K3D names that are not natives (managers, visual types, materials), the shader files, techniques, targets
    for o, v, t in inside:
        if t in abi:
            continue
        if re.fullmatch(r"K3D_[A-Za-z0-9_]+", t):
            add("k3d-name", t, o, v, "", "engine/src/LyN/K3D")
        elif re.fullmatch(r"[A-Za-z0-9_./\\]+\.fx", t):
            add("shader-file", t, o, v, "", "docs/formats/shader-audit.md")
        elif t.startswith("tech_"):
            add("shader-tech", t, o, v, "", "docs/formats/shader-audit.md")
        elif t.startswith(("RenderTargetID_", "Fire_RenderTarget")):
            add("render-target", t, o, v, "", "docs/formats/postprocess.md")
        elif re.fullmatch(r"SCR_eval_[A-Za-z0-9_]+", t):
            add("script-op", t, o, v, "", "engine/src/LyN/Script")
    # natives of the AI table that this build does not register
    names = set(texts)
    for n, idx in sorted(abi.items(), key=lambda kv: kv[1]):
        if n not in names:
            rows.append({"kind": "native-absent", "name": n, "source": "ps4-eboot",
                         "evidence": "AI-table index %d; the string is not in the PS4 name table" % idx,
                         "maps_to": "data/abi_map.csv", "in_windows": ""})
    # what the PS4 build has and the Windows one does not (platform and Gear names, the new texts)
    listed = {r["name"] for r in rows}
    for o, v, t in inside:
        if len(t) < 5 or t in listed or t in ZLIB_TEXTS or known_in_windows(t, blobs):
            continue
        if re.search(r"[A-Za-z]:[\\/]|\.(cpp|h|inl)$|SSL|Np|Sce|sce|\{|\"", t):
            continue
        if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_:./\\ %>()-]{4,}", t) and re.search(r"[a-z]{3}|FAILURE", t):
            add("ps4-only", t, o, v, "", "", False)
    return rows


# ---------------------------------------------------------------------------------------------------------------
# Commands

def open_files(args):
    d = args.ps4_dir or os.path.join(MAIN_CHECKOUT, "references", "ZOMBIPS4")
    w = args.windows_dir or os.path.join(MAIN_CHECKOUT, "references", "app_339230", "depot_339231")
    return Pool(os.path.join(d, "eboot.bin")), Pool(os.path.join(d, "Rabbids.orbis.f.prx")), read_windows(w)


def cmd_survey(args):
    eb, prx, blobs = open_files(args)
    abi = load_abi()
    texts = eb.texts()
    print("eboot: string pool va 0x%x-0x%x, %d strings (%d NUL-terminated)" % (
        eb.region[0], eb.region[1], len(eb.strings), sum(1 for s in eb.strings if s[3])))
    print("prx:   string pool va 0x%x-0x%x, %d strings" % (prx.region[0], prx.region[1], len(prx.strings)))
    paths = source_paths(texts)
    print("source paths: %d, by owner %s" % (len(paths), dict(collections.Counter(o for _, o in paths))))
    asserts = [t for t in texts if "Assertion Failed" in t]
    print("assert strings: %d (distinct files %d)" % (len(asserts), len({re.split(r"\(\d+\)", t)[0] for t in asserts})))
    print("coded log lines:", [(t, s + c) for t, s, c, _ in coded_logs(texts)])
    natives = [t for t in texts if t in abi]
    print("AI natives in the eboot: %d of %d; absent: %s" % (len(set(natives)), len(abi),
                                                           sorted(set(abi) - set(natives))))
    rx = re.compile(r"(?:rabbids_save|rabbids|sharedLib|ai|data|test|example|reflx|navigation|FIRe|snf|lynutils|gamenet|rendezvous|dominapse)::[A-Za-z0-9_:]+")
    classes = {m.group(0) for t in prx.texts() for m in rx.finditer(t)}
    fields = {t for t in prx.texts() if re.fullmatch(r"m_[A-Za-z0-9_]+", t)}
    print("prx: %d class names (::), %d m_ fields" % (len(classes), len(fields)))
    rows = classify(eb, abi, load_interfaces(), blobs)
    print("curated eboot rows by kind:", dict(collections.Counter(r["kind"] for r in rows)))
    print("  of which not in the Windows build:", dict(collections.Counter(r["kind"] for r in rows if r["in_windows"] == "no")))
    repo = repo_text()
    covered = collections.defaultdict(lambda: [0, 0])
    for r in rows:
        covered[r["kind"]][0] += 1
        covered[r["kind"]][1] += r["name"] in repo
    print("curated rows whose name already appears in docs/, engine/src/, data/ or tools/ (kind: rows, known):",
          {k: tuple(v) for k, v in covered.items()})
    prx_new = [t for t in prx.texts() if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_:]{4,}", t) and not known_in_windows(t, blobs)]
    print("prx identifier-like strings (5+) the Windows DLL lacks:", len(prx_new), prx_new[:5])
    lo, hi = lyn_region(eb)
    inside = [t for o, _, t, _ in eb.strings if lo <= o < hi]
    new = [t for t in inside if not known_in_windows(t, blobs)]
    print("eboot LyN-owned span 0x%x-0x%x: %d strings, %d (%.1f%%) not in the Windows build" % (
        lo, hi, len(inside), len(new), 100.0 * len(new) / len(inside)))
    prefix = collections.Counter(n.split("_")[0] for n in set(natives))
    print("natives per module prefix:", dict(sorted(prefix.items(), key=lambda kv: -kv[1])))
    pool_new = [t for t in texts if not known_in_windows(t, blobs)]
    print("whole pool: %d strings, %d not in the Windows build (third-party code included)" % (len(texts), len(pool_new)))


def cmd_csv(args):
    eb, prx, blobs = open_files(args)
    rows = classify(eb, load_abi(), load_interfaces(), blobs)
    rows.extend(module_rows(eb, "ps4-eboot"))
    rows.extend(module_rows(prx, "ps4-prx"))
    out = open(args.out, "w", newline="") if args.out else sys.stdout
    w = csv.DictWriter(out, fieldnames=FIELDS, lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    if args.out:
        out.close()
        print("wrote %d rows to %s" % (len(rows), args.out), file=sys.stderr)


def module_rows(pool, source):
    """The module's own name and original file name (the SCE_COMMENT PATH record and the dynamic tags)."""
    import struct
    pf = pool.pf
    rows = []
    for ph in pf.phdrs:
        if ph["type"] == 0x6fffff00:  # SCE_COMMENT: 'PATH', a record with the original path
            off = pf.seg_file_off(ph)
            if off is not None:
                m = re.search(rb"[A-Za-z]:/[\x20-\x7e]+", pf.data[off:off + ph["filesz"]])
                if m:
                    rows.append({"kind": "module-path", "name": m.group(0).decode(), "source": source,
                                 "evidence": "SCE_COMMENT segment (file offset 0x%x)" % off, "maps_to": "", "in_windows": ""})
    tb = pf.dyn_tables()
    if tb:
        for ph in pf.phdrs:
            if ph["type"] == 2:
                base = pf.seg_file_off(ph)
                for i in range(ph["filesz"] // 16):
                    tag, val = struct.unpack_from("<QQ", pf.data, base + 16 * i)
                    if tag == 0:
                        break
                    if tag == 0x6100000d:  # SCE_MODULE_INFO
                        rows.append({"kind": "module-name", "name": pf.cstr(tb["strtab"] + (val & 0xffffffff)).decode(),
                                     "source": source, "evidence": "SCE_MODULE_INFO dynamic tag", "maps_to": "",
                                     "in_windows": ""})
    return rows


def cmd_logs(args):
    eb, _, _ = open_files(args)
    print("| tag | severity | code | text |\n|---|---|---|---|")
    for t, s, c, text in coded_logs(eb.texts()):
        print("| `%s` | %s | %s | %s |" % (t, s, c, text.replace("|", "\\|")))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["survey", "csv", "logs"])
    ap.add_argument("--ps4-dir")
    ap.add_argument("--windows-dir")
    ap.add_argument("--out")
    args = ap.parse_args()
    {"survey": cmd_survey, "csv": cmd_csv, "logs": cmd_logs}[args.command](args)


if __name__ == "__main__":
    main()
