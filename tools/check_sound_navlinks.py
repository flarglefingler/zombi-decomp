"""The sound path layer's segment navlinks (docs/formats/nav.md 3.7, formats/sound.md).

The 18 shipped kind-1 navlinks of navigation layer 7 are sampled in the level states that load
them: what Pilot makes of each (the sub-links `0x44CA90` builds, where they run) or why it makes
none; a path across one of them and the same path without them; and the sound the propagation
probe gives at two places on either side of a Nursery link, with and without them (a zombie's
growl: set filter 0x40000000 opts it in, the cutoff it ends at).

    python3 tools/check_sound_navlinks.py     (ZD_DATA, ZD_SOUND, ZD_NAV or ZD_SOUND's directory)

Environment: ZD_DATA the Data directory, ZD_SOUND the zd_sound binary (zd_nav is beside it).
"""
import os
import re
import subprocess
import sys

DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
SOUND = os.environ.get("ZD_SOUND", "engine/build/zd_sound")
NAV = os.environ.get("ZD_NAV", os.path.join(os.path.dirname(SOUND), "zd_nav"))

# state -> the segment links' client ids the level holds (the id's high word is the .wor that owns it)
STATES = [
    ("M11_GasStationSAS1toGasStation", "Brick Lane gas station"),
    ("M12_NurserySAS1toNursery", "Brick Lane nursery"),
    ("M04M05_FrontGatesSASshelter", "Front gates"),
    ("M06_PalaceSAS1", "Palace"),
]


def run(cmd, env=None):
    e = dict(os.environ)
    if env:
        e.update(env)
    p = subprocess.run(cmd, capture_output=True, text=True, env=e)
    return p.stdout + p.stderr


def links(state, env=None):
    out = run([NAV, DATA, "--wog", state, "--links"], env)
    made = {}
    cur = None
    for line in out.splitlines():
        m = re.match(r"link ([0-9A-F]+) client ([0-9A-F]+) layer (\d+) kind (\d+) type (\d+)", line)
        if m:
            cur = None
            if m.group(4) == "1":
                cur = made.setdefault(m.group(2), {"type": int(m.group(5)), "sides": [[], []]})
            continue
        m = re.match(r"\s+side (\d) tri ([0-9A-F]+):(\d+) \(([-\d.]+), ([-\d.]+), ([-\d.]+)\) \.\. \(([-\d.]+), ([-\d.]+), ([-\d.]+)\)", line)
        if m and cur is not None:
            side = int(m.group(1))
            cur["sides"][side].append((int(m.group(2), 16), int(m.group(3)),
                                       [float(m.group(i)) for i in (4, 5, 6, 7, 8, 9)]))
    failed = [l for l in out.splitlines() if "triangles not found" in l]
    return made, failed


def box(entries):
    pts = []
    for _, _, c in entries:
        pts += [c[0:3], c[3:6]]
    lo = [min(p[i] for p in pts) for i in range(3)]
    hi = [max(p[i] for p in pts) for i in range(3)]
    return "x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f" % (lo[0], hi[0], lo[1], hi[1], lo[2], hi[2])


def main():
    total_made = 0
    for state, name in STATES:
        made, failed = links(state)
        total_made += len(made)
        print("%s (%s): %d segment links made, %d refused" % (state, name, len(made), len(failed)))
        for f in failed:
            print("  " + (f.split(": ", 1)[1] if f.startswith(("warning: ", "[")) else f))  # (the coded line's prefix, [Pilot]WAR9002: )
        for cid in sorted(made):
            m = made[cid]
            n = len(m["sides"][0])
            meshes = sorted({e[0] for s in m["sides"] for e in s})
            print("  link %s type %d: %d sub-links; side 0 %s; side 1 %s; mesh %s" %
                  (cid, m["type"], n, box(m["sides"][0]), box(m["sides"][1]), ",".join(str(x) for x in meshes)))
    # the same Nursery link with and without: paths that cross it (layer 7, radius 0.3, at the sound
    # probe's offsets) and the sound
    print("paths over the nursery's link AFD0835D00000009..D (layer 7):")
    for a, b in [("41.5,202.0,-11.3", "38.5,200.0,-11.3"), ("41.5,202.0,-11.3", "39.0,202.0,-11.3")]:
        for tag, env in (("with", None), ("without", {"ZD_NAV_NO_SEGMENT_LINKS": "1"})):
            out = run([NAV, DATA, "--wog", "M12_NurserySAS1toNursery", "--layer", "7", "--radius", "0.3",
                       "--path", "%s:%s" % (a, b)], env)
            head = [l for l in out.splitlines() if l.startswith("path ")]
            pts = [l for l in out.splitlines() if l.strip().startswith("point")]
            link = sum(1 for l in pts if l.endswith(" link"))
            m = re.search(r"code (\d+), (\w+)( path)?, length ([\d.]+)", head[0]) if head else None
            print("  %s -> %s %s: %s, %d points, %d link point(s)" %
                  (a, b, tag, m.group(0) if m else "?", len(pts), link))
    print("the propagation probe's cutoff (Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl, listener -> source, Nursery):")
    for cam, src in [("41.5,202.0,-11.3", "38.5,200.0,-11.3"), ("41.5,202.0,-11.3", "39.0,202.0,-11.3")]:
        for tag, env in (("with", None), ("without", {"ZD_NAV_NO_SEGMENT_LINKS": "1"})):
            out = run([SOUND, DATA, "--wog", "M12_NurserySAS1toNursery", "--source-set",
                       "Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl.set", "--source", src, "--source-only", "--camera", cam,
                       "--seconds", "3", "--probe-propagation", "--render", "/tmp/zdecomp-check-sound-navlinks.wav"], env)
            lp = [re.search(r"low-pass (\d+) Hz", l).group(1) for l in out.splitlines() if "source voice" in l]
            print("  %s -> %s %s links: low-pass %s Hz" % (cam, src, tag, lp[-1] if lp else "?"))
    # 0x418BB0's hinge frame (not transcribed) is needed by a link between meshes whose up axes differ
    # by 5 degrees or more: no path over the sound meshes of these states asks for it
    for state in ("M12_NurserySAS1toNursery", "M11_GasStationSAS1toGasStation"):
        out = run([NAV, DATA, "--wog", state, "--layer", "7", "--sweep", "300"])
        n = len([l for l in out.splitlines() if l.startswith("sweep ") and not l.startswith("sweep:")])
        print("%s: %d layer-7 paths, %d hinge frames asked for" % (state, n, out.count("hinge frame")))
    print("%d segment links made in the four states" % total_made)
    return 0


if __name__ == "__main__":
    sys.exit(main())
