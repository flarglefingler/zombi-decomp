#!/usr/bin/env python3
"""The censuses behind the player / GamePad / UI paths that no shipped data reaches (docs/open-traces/a-player-ui.md).

Each part states a count over the game data; a part that finds a user moves its item out of "unreachable".

  scanner     every scanner pickable of type 0x4B (a message) has m_messageLdType 2: the code of 0x101DAD30's
              ldType 1 branch (the menu bank's text of m_Text_Oasis_ID) is mirrored and unreached (OT-0270)
  calibration the player's only rabbids::PlayableActor (PC_Actor.obj) has no CalibrationCurve in its move, rotation
              and view tweaks (0x100E3290 / 0x100E33B0 are not needed: OT-0238, OT-0261)
  powerups    inventory types 0xD1, 0xD2 and 0xD6 (209, 210, 214: the power-ups) are in no loot list and in no
              placed pickup: their prefabs are only in the kit's _kit_PC_Pickable.wor (OT-0311)
  loot        the one scanner pickable of type 0xB is the kit's Message.obj (the online message's, with the
              only rabbids::Message): the scanner's loot sequence (0x101DC9F1: class 0x7C15CA88, the rendezvous
              interface) has no offline user (OT-0269)
  masks       the controller's set 1 mask (0x7FFF3FFF, filled by 0x101997A0) leaves out menu actions 0x10E,
              0x10F and 0x11F: the keyboard table binds 0x10E and the Xbox table 0x10E and 0x10F, which no
              code reads (OT-0263)
  dps         the _fireDPSId names the nine movies register and the gamecode makes elements of have distinct
              CRC32s: FIRe's registry finds an entry by the name's CRC32 (0xAB7530 -> 0xAB5610 with the
              standard table at 0xCFC5A8, seed 0), the engine's by the name (OT-0252)

Uses the installed game Data; nothing enters the repo.
"""

import collections
import os
from pathlib import Path
import re
import sys
import zlib

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import level_scripts as ls  # noqa: E402

DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
POWER_UPS = {209, 210, 214}
KIT = "_kit_PC_Pickable.wor"


def fields(d, node, wanted, path, out):
    """Every node named in `wanted`, with the names of its parents."""
    name = d.names(node.hash)
    if name in wanted:
        try:
            value = node.value
        except Exception:
            value = None
        out.append((tuple(path), name, value))
    for child in node.children or []:
        fields(d, child, wanted, path + [name], out)


def instances(d, cls, wanted):
    for key, name, c, reflx in d.instances(cls):
        roots, _ = d.reflx(reflx)
        out = []
        for root in roots:
            fields(d, root, wanted, [], out)
        yield key, name, out


def scanner(d):
    types = collections.Counter()
    for _, _, out in instances(d, "rabbids::ScannerPickable", {"m_type", "m_messageLdType"}):
        found = {name: value for _, name, value in out}
        if found.get("m_type") == 0x4B:
            types[found.get("m_messageLdType")] += 1
    print(f"scanner: messages (type 0x4B) by m_messageLdType: {dict(sorted(types.items(), key=str))}")
    assert types and set(types) == {2}, "a message pickable has an m_messageLdType other than 2"


def calibration(d):
    curves = []
    actors = 0
    for _, name, out in instances(d, "rabbids::PlayableActor", {"CalibrationCurve"}):
        actors += 1
        curves += [value for _, _, value in out]
    print(f"calibration: {actors} PlayableActor(s), {len(curves)} CalibrationCurve fields, values {sorted(set(curves))}")
    assert actors == 1 and curves and set(curves) == {0}, "a CalibrationCurve is set"


def powerups(d):
    loot = collections.Counter()
    for _, _, out in instances(d, "rabbids::AI_InteractiveObjectCallback", {"m_type"}):
        for path, _, value in out:
            if "m_itemsToLoot" in path:
                loot[value] += 1
    used = sorted(t for t in loot if t in POWER_UPS)
    pickups = []
    for key, name, out in instances(d, "rabbids::PickableObject", {"m_Pickable_InventoryType"}):
        if any(value in POWER_UPS for _, _, value in out):
            pickups.append((name, sorted(d.obj_worlds.get(key, []))))
    print(f"powerups: loot lists name types {used}; pickups of those types: {sorted(pickups)}")
    assert not used, "a loot list holds a power-up"
    assert pickups and all(worlds == [KIT] for _, worlds in pickups), "a power-up pickup is placed in a level"


def loot(d):
    types = collections.Counter()
    found = []
    for key, name, out in instances(d, "rabbids::ScannerPickable", {"m_type"}):
        value = {n: v for _, n, v in out}.get("m_type")
        types[value] += 1
        if value == 0xB:
            found.append((name, sorted(d.obj_worlds.get(key, []))))
    messages = [(name, sorted(d.obj_worlds.get(key, []))) for key, name, _, _ in d.instances("rabbids::Message")]
    print(f"loot: scanner pickables of type 0xB {found}; rabbids::Message objects {messages}")
    assert types[0xB] == 1 and found == messages == [("Message.obj", ["_kit_interne.wor"])], "a type 0xB pickable"


def masks(d):
    disabled = {0x10E, 0x10F, 0x11F}
    bound = {}
    for _, _, _, rk in d.instances("rabbids::PlayerManager"):
        roots, _ = d.reflx(rk)
        for root in roots:
            for table in ("m_PadMapping_KeyboardMouse", "m_PadMapping_Xbox360Pad"):
                actions = set()
                for element in root.get(table).children:
                    binding = element.get("m_BindedActions")
                    if binding is not None:
                        actions.update(v for v, _ in binding.elements())
                bound[table] = sorted(actions & disabled)
    print(f"masks: bound menu actions the set 1 mask leaves out: {bound}")
    assert bound == {"m_PadMapping_KeyboardMouse": [0x10E], "m_PadMapping_Xbox360Pad": [0x10E, 0x10F]}

def dps(data):
    from zombi.bfz import BfzLibrary
    from zombi.fir import parse
    lib = BfzLibrary(data)
    movies, _, _ = parse(lib.read(0x44D02AB8))
    names = collections.defaultdict(set)
    for m in movies:
        for name in set(re.findall(rb"dps_[A-Za-z0-9_]*", lib.read(m.key))):
            names[name.decode()].add("movie")
    literal = re.compile(r'"(dps_[A-Za-z0-9_]*|viseur[0-9A-Za-z]*|hitScreen)"')
    for path in (ROOT / "engine/src/gamecode").rglob("*.cpp"):
        for name in literal.findall(path.read_text(errors="replace")):
            names[name].add("gamecode")
    by_crc = collections.defaultdict(list)
    for name in names:
        by_crc[zlib.crc32(name.encode())].append(name)
    clashes = [sorted(v) for v in by_crc.values() if len(v) > 1]
    print(f"dps: {len(names)} names, {len(by_crc)} distinct CRC32s, clashes {clashes}")
    assert len(names) > 300 and not clashes, "two registered names share a CRC32"


def main():
    assert DATA.is_dir(), "provide the shipped Data (ZD_DATA)"
    d = ls.Data(DATA, DATA.parent)
    scanner(d)
    calibration(d)
    powerups(d)
    loot(d)
    masks(d)

    dps(DATA)
    print("ok  the player / UI censuses hold")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
