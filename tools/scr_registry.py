#!/usr/bin/env python3
"""Read the PC EXE's SCR opcode and component-interface registrations.

The EXE is read from the user's install and is never copied into the repository. This is a
trace aid, not the runtime dispatch table: an opcode still needs its handler ported and checked.

Usage: python tools/scr_registry.py /path/to/ZOMBI.exe [--used /path/to/Data]
"""

import argparse
from collections import Counter
from pathlib import Path

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM
from capstone.x86 import X86_OP_MEM
import pefile

from zombi.bfz import BfzLibrary
from zombi.resource import Resource
from zombi.scr import read_procedure_list, read_rule_list, read_script_function


# 0x7D7630 and 0x7EEA90 add their component IDs at this+0x10 to the
# family ID. The shipped visual words establish ID 3; the PAR modifier's
# component ID is 10 (0x7ECAB0), and its 0x0064000A word is shipped in
# Helico_LIB.efl. Other interfaces must be added after identifying their ID.
REGISTRATIONS = ((0x618F30, 0x61BCE5, 0), (0x657520, 0x6678FD, 0),
                 (0x7D7630, 0x7D9998, 3), (0x7EEA90, 0x7EF1C4, 10))
NATIVE_REGISTER = 0xB7E6E0  # AI native registry call, e.g. 0x7550F2 for OBJ_MDFGet


def registry(exe: Path):
    pe = pefile.PE(str(exe), fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    dis = Cs(CS_ARCH_X86, CS_MODE_32)
    dis.detail = True
    dis.skipdata = True
    entries = {}
    for start, end, interface in REGISTRATIONS:
        code = pe.get_data(start - base, end - start)
        instructions = list(dis.disasm(code, start))
        for i, instruction in enumerate(instructions):
            if instruction.mnemonic != "add" or len(instruction.operands) != 2:
                continue
            imm = instruction.operands[1]
            if imm.type != X86_OP_IMM or imm.imm < 0x10000:
                continue
            op = imm.imm + interface
            name = ""
            for following in instructions[i + 1:i + 8]:
                if following.mnemonic != "mov" or len(following.operands) != 2:
                    continue
                value = following.operands[1]
                if value.type != X86_OP_IMM or not (0xC00000 <= value.imm < 0xD00000):
                    continue
                raw = pe.get_data(value.imm - base, 96)
                name = raw.split(b"\0", 1)[0].decode("latin1", "replace")
                break
            if not name:
                continue
            handler = 0
            for previous in instructions[max(0, i - 25):i]:
                if previous.mnemonic != "mov" or len(previous.operands) != 2:
                    continue
                value = previous.operands[1]
                if value.type == X86_OP_IMM and 0x600000 <= value.imm < 0x850000:
                    handler = value.imm
            entries[op] = (handler, name)
    return entries


def native_registry(exe: Path, used=None):
    """Find shipped ...FFFF AI natives registered outside the main SCR opcode tables.

    0x7550C1/0x7550F2 show the pattern: an entry on the stack holds handler at
    [base], opcode at [base+8] and name pointer at [base+0x14], then calls
    0xB7E6E0. Search every direct call in .text, not one hand-picked native family.
    """
    pe = pefile.PE(str(exe), fast_load=True)
    section = next(s for s in pe.sections if s.Name.startswith(b".text"))
    code = section.get_data()
    base = pe.OPTIONAL_HEADER.ImageBase + section.VirtualAddress
    dis = Cs(CS_ARCH_X86, CS_MODE_32)
    dis.detail = True
    dis.skipdata = True
    entries = {}
    for offset in range(len(code) - 5):
        if code[offset] != 0xE8:
            continue
        target = base + offset + 5 + int.from_bytes(code[offset + 1:offset + 5],
                                                    "little", signed=True)
        if target != NATIVE_REGISTER:
            continue
        window = max(0, offset - 120)
        moves = []
        for ins in dis.disasm(code[window:offset + 5], base + window):
            try:
                if (ins.mnemonic == "mov" and len(ins.operands) == 2 and
                        ins.operands[0].type == X86_OP_MEM and
                        ins.operands[1].type == X86_OP_IMM):
                    moves.append((ins.address, ins.operands[0].mem.base,
                                  ins.operands[0].mem.disp, ins.operands[1].imm))
            except Exception:  # Capstone marks skipdata as non-instructions.
                pass
        candidates = [m for m in moves if m[3] != 0xFFFFFFFF and
                      m[3] & 0xFFFF == 0xFFFF and m[3] >= 0x10000 and
                      (used is None or m[3] in used)]
        if not candidates:
            continue
        ident = candidates[-1]
        handler = 0
        name = ""
        for address, register, displacement, value in moves:
            if register != ident[1]:
                continue
            if (address < ident[0] and displacement == ident[2] - 8 and
                    0x400000 <= value < 0xC00000):
                handler = value
            if (address > ident[0] and displacement == ident[2] + 12 and
                    0xC00000 <= value < 0xD00000):
                raw = pe.get_data(value - pe.OPTIONAL_HEADER.ImageBase, 96)
                name = raw.split(b"\0", 1)[0].decode("latin1", "replace")
        if name:
            entries[ident[3]] = (handler, name)
    return entries


def used_words(data: Path):
    library = BfzLibrary(data)
    words = Counter()
    for key, locations in library._by_key.items():
        suffix = Path(locations[0][1].name).suffix.lower()
        if suffix not in (".eru", ".efg", ".efl", ".efc"):
            continue
        resource = Resource(library.read(key))
        if suffix == ".eru":
            streams = (stream for rule in read_rule_list(resource).rules
                       for stream in (rule.inputs, rule.outputs, rule.execution))
        elif suffix == ".efc":
            streams = (read_script_function(resource).nodes,)
        else:
            streams = (procedure.nodes for procedure in read_procedure_list(resource).procedures)
        for stream in streams:
            words.update(stream)
    return words


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--used", type=Path, metavar="DATA")
    args = parser.parse_args()
    used = used_words(args.used) if args.used else None
    entries = registry(args.exe)
    entries.update(native_registry(args.exe, used))
    for op, (handler, name) in sorted(entries.items()):
        count = used[op] if used is not None else 0
        if used is not None and not count:
            continue
        print(f"{op:08X} {handler:08X} {count:5} {name}")
    print(f"registered {len(entries)}; " +
          (f"{sum(op in used for op in entries)} opcode words present in the shipped code"
           if used is not None else "use --used for a code-word inventory"))


if __name__ == "__main__":
    main()
