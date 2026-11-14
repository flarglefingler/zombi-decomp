#!/usr/bin/env python3
"""Rewrites the sequencer records an earlier build wrote in the wrong form into a NEW save folder.

    tools/save_repair.py SOURCE_FOLDER NEW_FOLDER [--data DIR] [--slot N]

Builds before 2026-11-14 saved a sequencer whose own `m_Save` is off (its sequences carry the flag instead: 173 of
the data's 789 sequencers, the usual `SEQSAV_*` pattern) with `complete` set once all its sequences had run, and no
`details`. The DLL writes such a sequencer's record only when a saved sequence runs (`0x10248B10` -> `0x10248D30`:
`complete` clear, one `details` byte per sequence with bit 1 for each saved sequence that is complete); the final
"all complete" step (`0x10248A70`) writes a record only for a sequencer saved as a whole (`m_Save` without `m_Reinit`,
`+0x43`). Read back, a `complete` record restores the sequencer's own bypass lists only, while the retail record
restores each saved sequence complete and runs its own `m_Skip` (`0x10248CA0`): the `SEQSAV_Kill_M14_Activator` that
switches the Circus arena's scripts off on a revisit (the Prepper's "bag" talk, the crowd's reactions) never did, and
the same holds for 51 sequencers of a late-game save (docs/gameplay/flow/saves.md, Sequencer records).

This tool turns each such record into the one the DLL would have written: `complete` 0 and a `details` byte per
sequence, 1 where the sequence has `m_Save`. It reads the data's sequencers for that (the game's own Data, as the
other tools; the archives are indexed on the first run, about 15 s), changes nothing else (the sizes of the
containers around a record and the file's checksum and size are recomputed) and never writes into SOURCE_FOLDER:
NEW_FOLDER must not exist or be empty, and gets the other files of the slot copied unchanged. Needs the venv's
Python (dissect.util).
"""

import argparse
from pathlib import Path
import shutil
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zombi import reflection  # noqa: E402

DEFAULT_DATA = Path(__file__).resolve().parent.parent / "references/app_339230/depot_339231/Data"
H_WORLDS = reflection.name_hash("worlds")
H_RECORDS = reflection.name_hash("sequencerLDComplete")
H_AIREF = reflection.name_hash("aiRef")
H_KEY = reflection.name_hash("ownerKey")
H_COMPLETE = reflection.name_hash("complete")
H_DETAILS = reflection.name_hash("details")
CONTAINER = 0x80000000


class Node:
    """One node of the save's reflection tree with where it sits in the file (docs/formats/reflection.md)."""

    def __init__(self, data, p, parent):
        self.parent = parent
        self.header = p
        self.hash, self.type, self.flags, _, self.size = struct.unpack_from("<IBBHI", data, p)
        self.body = p + 12
        self.children = []
        self.value = None
        self.elements = 0  # a flagged array's element count, 0 for a plain node
        if self.size & CONTAINER:
            count = struct.unpack_from("<I", data, self.body)[0]
            self.end = self.body + 4 + (self.size & ~CONTAINER)
            q = self.body + 4
            if self.flags & 0x10:
                self.elements = struct.unpack_from("<I", data, q + 9)[0]
                self.elements_at = q + 9
                q += 13
            if count:
                for _ in range(count):
                    child = Node(data, q, self)
                    self.children.append(child)
                    q = child.end
        else:
            self.end = self.body + self.size
            self.value = data[self.body:self.end]

    def child(self, name_hash):
        return next((c for c in self.children if c.hash == name_hash), None)


def read_save(path):
    data = bytearray(Path(path).read_bytes())
    magic, _, _, size = struct.unpack_from("<4I", data)
    assert magic == 0x464D5453 and size == len(data) - 16, f"{path}: not a save file"
    return data, Node(data, 16, None)


def write_save(data):
    """The STMF envelope's size and sum of the payload's 32-bit words (0xBC3420)."""
    struct.pack_into("<I", data, 12, len(data) - 16)
    words = struct.unpack_from(f"<{(len(data) - 16) // 4}I", data, 16)
    struct.pack_into("<I", data, 4, sum(words) & 0xFFFFFFFF)


def sequencer_records(root):
    """(map id, record node, key, complete node, details node) of every sequencer record, in file order."""
    for world in root.child(H_WORLDS).children:
        map_node = world.child(reflection.name_hash("mapId"))
        map_id = struct.unpack_from("<i", map_node.children[0].child(reflection.name_hash("m_value")).value)[0]
        for record in world.child(H_RECORDS).children:
            ref = record.child(H_AIREF).children[0]  # the field holds one struct
            key = struct.unpack_from("<I", ref.child(H_KEY).value)[0]
            yield map_id, record, key, record.child(H_COMPLETE), record.child(H_DETAILS)


def details_set(data, details, new):
    """Replaces a record's details bytes with `new`, growing the nodes around it by the difference (the node
    headers precede the change, so the offsets of earlier nodes hold)."""
    delta = len(new) - details.elements
    elements_start = details.elements_at + 4
    data[elements_start:details.end] = bytes(new)
    struct.pack_into("<I", data, details.elements_at, len(new))
    struct.pack_into("<I", data, details.elements_at - 5, len(new))  # the array's byte size, 1 per element
    node = details
    while node is not None:  # the sizes as they stand now: another record of the same containers changed them
        size = struct.unpack_from("<I", data, node.header + 8)[0]
        struct.pack_into("<I", data, node.header + 8, (size & ~CONTAINER) + delta | CONTAINER)
        node = node.parent


def sequencer_table(data_dir):
    """{object key: (saved as a whole, [m_Save of each sequence])} of every rabbids::Sequencer_LD of the data."""
    import level_scripts  # needs dissect.util: the venv's Python

    depot = data_dir.parent
    data = level_scripts.Data(data_dir, depot)
    table = {}
    for key, _name, _cls, reflx in data.instances("rabbids::Sequencer_LD"):
        roots, _ = data.reflx(reflx)
        root = roots[0]

        def flag(node, name):
            field = node.get(name)
            return bool(field is not None and field.value)

        sequences = root.get("m_Sequences")
        saves = [flag(s, "m_Save") for s in (sequences.children if sequences is not None else [])]
        table[key] = (flag(root, "m_Save") and not flag(root, "m_Reinit"), saves)
    return table


def repair(source, data_dir):
    """The repaired file's bytes and the list of the records changed."""
    table = sequencer_table(data_dir)
    data, root = read_save(source)
    changed = []
    # from the end of the file to its start: a record's growth moves only what follows it
    for map_id, record, key, complete, details in reversed(list(sequencer_records(root))):
        if not complete.value[0] or key not in table:
            continue
        whole, saves = table[key]
        if whole:
            continue
        data[complete.body] = 0
        details_set(data, details, [1 if s else 0 for s in saves])
        changed.append((map_id, key, saves))
    write_save(data)
    return data, list(reversed(changed))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", help="the save folder to read (never written)")
    parser.add_argument("new", help="a new or empty folder for the repaired copy")
    parser.add_argument("--data", default=str(DEFAULT_DATA), help="the game's Data directory")
    parser.add_argument("--slot", type=int, default=0)
    args = parser.parse_args()
    source, new = Path(args.source).resolve(), Path(args.new).resolve()
    assert source.is_dir(), f"{source}: not a folder"
    assert new != source and source not in new.parents and new not in source.parents, "NEW must be a separate folder"
    assert not new.exists() or not any(new.iterdir()), f"{new}: not empty"
    name = f"ZombiU_data_{args.slot}"
    data, changed = repair(source / name, Path(args.data))
    new.mkdir(parents=True, exist_ok=True)
    for other in source.iterdir():
        if other.is_file() and other.name != name:
            shutil.copy2(other, new / other.name)
    (new / name).write_bytes(data)
    for map_id, key, saves in changed:
        print(f"map {map_id}: sequencer {key:08X}  complete 1 -> details {''.join('1' if s else '0' for s in saves)}")
    print(f"{len(changed)} record(s) rewritten; {new / name}")


if __name__ == "__main__":
    main()
