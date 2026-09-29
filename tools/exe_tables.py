"""Extract reference tables from ZOMBI.exe.

Writes:
  data/resource_types.json   every resource type the engine knows: tag, format version, extension
  data/serializer_labels.csv every labeled field read: call site, primitive, label

The serializer primitives take a label string next to each field. The labels are
stringified source expressions from the original engine (e.g. "pt_Sec->flags",
"newSnk->m_bankCount"), so they name the real struct members a loader fills in.

Usage:
  python tools/exe_tables.py <depot_dir> <data_dir>
"""

import csv
import json
import struct
import sys
from pathlib import Path

import pefile
from capstone import CS_ARCH_X86, CS_MODE_32, Cs

# Addresses specific to the Steam PC build (exe timestamp 2021-11-11).
RESOURCE_TYPE_TABLE = 0xC65B80
RESOURCE_TYPE_COUNT = 162
SERIALIZERS = {
    0x468440: "u32",   # zd_Stream_SerializeU32
    0x4683D0: "u16",   # zd_Stream_SerializeU16
    0x467F40: "unk_467f40",
    0x468560: "unk_468560",
}


def load(exe_path):
    pe = pefile.PE(exe_path, fast_load=True)
    return pe, pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()


def cstr(img, base, va, printable_only=True):
    raw = img[va - base : va - base + 128].split(b"\0")[0]
    if printable_only and not all(32 <= c < 127 for c in raw):
        return None
    return raw.decode("latin1")


def resource_types(img, base):
    types = []
    for i in range(RESOURCE_TYPE_COUNT):
        va = RESOURCE_TYPE_TABLE + 0x18 * i
        raw = img[va - base : va - base + 0x18]
        types.append({
            "index": i,
            "tag": raw[:8].split(b"\0")[0].decode("latin1"),
            "version": struct.unpack_from("<I", raw, 8)[0],
            "ext": raw[12:24].split(b"\0")[0].decode("latin1"),
        })
    return types


def serializer_labels(pe, img, base):
    text = pe.sections[0]
    data = text.get_data()
    text_va = base + text.VirtualAddress
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    rows = []
    i = data.find(b"\xe8")
    while i != -1 and i + 5 <= len(data):
        target = text_va + i + 5 + struct.unpack_from("<i", data, i + 1)[0]
        if target in SERIALIZERS:
            site = text_va + i
            window = None
            for back in range(24, 4, -1):
                insns = list(md.disasm(data[i - back : i + 5], site - back))
                if insns and insns[-1].address == site:
                    window = insns
                    break
            label = None
            for ins in reversed(window or []):
                if ins.mnemonic == "push" and ins.op_str.startswith("0x"):
                    value = int(ins.op_str, 16)
                    if 0xC00000 <= value < 0xD40000:
                        label = cstr(img, base, value)
                    break
            rows.append((site, SERIALIZERS[target], label or ""))
        i = data.find(b"\xe8", i + 1)
    return rows


def main():
    depot = Path(sys.argv[1])
    out = Path(sys.argv[2])
    pe, base, img = load(depot / "ZOMBI.exe")

    types = resource_types(img, base)
    with open(out / "resource_types.json", "w") as f:
        json.dump(types, f, indent=1)
    print(f"resource types:    {len(types)} -> {out / 'resource_types.json'}")

    rows = serializer_labels(pe, img, base)
    with open(out / "serializer_labels.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["call_site", "primitive", "label"])
        for site, prim, label in rows:
            w.writerow(["0x%08x" % site, prim, label])
    labeled = sum(1 for r in rows if r[2])
    print(f"serializer calls:  {len(rows)} ({labeled} with labels) -> {out / 'serializer_labels.csv'}")


if __name__ == "__main__":
    main()
