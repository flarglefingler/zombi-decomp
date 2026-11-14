#!/usr/bin/env python3
"""Prints what differs between two save folders (or two ZombiU_data_N files): the world records per map.

    tools/save_diff.py BEFORE AFTER [--slot N] [--all] [--keys K,K...]

BEFORE and AFTER are save folders (the files `ZombiU_data_<slot>` inside) or the data files themselves. For each
map's world (`rabbids_save::World`, one per map id) it lists, per record collection (doors, sequencers, scanner
pickables, pickups, ...), the records added, removed and changed, the doors in full (state, released-lock bits,
digicode). Read only: nothing is written. A save write that reverts a door to its default shows here as a
`doors  AFD0B96C  changed  state 2 released 0x1 code -1 -> state 0 released 0 code -1` line.
"""

import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zombi.reflection import parse_node  # noqa: E402


def read_save(path):
    data = Path(path).read_bytes()
    magic, checksum, version, size = struct.unpack_from("<4I", data)
    assert magic == 0x464D5453 and size == len(data) - 16, f"{path}: not a save file"
    node, end = parse_node(data, 16)
    assert end == len(data), f"{path}: payload length"
    return node


def child(node, name):
    field = node.get(name)
    if field is None:
        return None
    return field.children[0] if field.type == 0x20 and not field.is_array and field.children else field


def val(node, name, default=None):
    c = child(node, name)
    return default if c is None else c.value


def worlds(profile):
    out = {}
    array = child(profile, "worlds")
    for world in (array.children if array is not None else []):
        out[val(child(world, "mapId"), "m_value")] = world
    return out


def describe(collection, record):
    """One line for a record, the fields that carry state."""
    if collection == "doors":
        return f"state {val(record, 'state')} released {val(record, 'unlockedBlockers'):#x} code {val(record, 'code')}"
    if collection == "scannerPickables":
        return f"state {val(record, 'state')}"
    if collection == "sequencerLDComplete":
        details = child(record, "details")
        count = len(details.children) if details is not None and details.children else 0
        return f"complete {val(record, 'complete')} details {count}"
    parts = []
    for name in ("done", "taken", "unfold", "dontRespawn", "explosed", "scanned", "state", "index", "ammoRemaining"):
        v = val(record, name)
        if v is not None:
            parts.append(f"{name} {v}")
    inventory = child(record, "inventory")
    if inventory is not None:
        items = child(inventory, "items")
        parts.append(f"items {len(items.children) if items is not None else 0}")
    return " ".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("before")
    parser.add_argument("after")
    parser.add_argument("--slot", type=int, default=0)
    parser.add_argument("--all", action="store_true", help="also list the unchanged maps' record counts")
    parser.add_argument("--keys", default="", help="only these owner keys (hex, comma separated)")
    args = parser.parse_args()
    keys = {int(k, 16) for k in args.keys.split(",") if k}

    def locate(p):
        p = Path(p)
        return p / f"ZombiU_data_{args.slot}" if p.is_dir() else p

    before = worlds(read_save(locate(args.before)))
    after = worlds(read_save(locate(args.after)))
    names = ["doors", "sequencerLDComplete", "spawnerTemplates", "activatorEvents", "ladders", "pickableObjects",
             "C4Walls", "mountedWeapons", "hub", "scannerPickables", "hordes", "lootInventories", "dialogsByMission"]
    total = 0
    for map_id in sorted(set(before) | set(after)):
        if map_id not in after:
            print(f"map {map_id}: world REMOVED")
            total += 1
            continue
        if map_id not in before:
            print(f"map {map_id}: world ADDED")
            total += 1
        a_world = after[map_id]
        b_world = before.get(map_id)
        lines = []
        for name in names:
            def collect(world):
                field = child(world, name) if world is not None else None
                out = {}
                for record in (field.children if field is not None else []):
                    ref = child(record, "aiRef")
                    if ref is not None:
                        out[val(ref, "ownerKey")] = describe(name, record)
                return out
            old, new = collect(b_world), collect(a_world)
            for key in sorted(set(old) | set(new)):
                if keys and key not in keys:
                    continue
                if key not in new:
                    lines.append(f"  {name:20s} {key:08X} removed  {old[key]}")
                elif key not in old:
                    lines.append(f"  {name:20s} {key:08X} added    {new[key]}")
                elif old[key] != new[key]:
                    lines.append(f"  {name:20s} {key:08X} changed  {old[key]} -> {new[key]}")
        if lines:
            print(f"map {map_id}:")
            print("\n".join(lines))
            total += len(lines)
        elif args.all:
            print(f"map {map_id}: unchanged")
    print(f"{total} difference(s)")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
