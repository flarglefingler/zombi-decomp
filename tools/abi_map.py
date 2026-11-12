"""Build the engine <-> gamecode ABI map for ZOMBI (PC).

The engine (ZOMBI.exe) reads AIFunctionsMapping.txt at startup and builds a
table of function pointers indexed by the numbers in that file. The gamecode
DLL (Rabbids.win32.f.dll) gets that table from ai::EngineInterface and calls
engine functions as table[index].

This script joins three sources into one CSV:
  - AIFunctionsMapping.txt          index -> name
  - ZOMBI.exe registration calls    name  -> script wrapper + native entry point
  - Rabbids.win32.f.dll call sites  index -> number of call sites

Usage:
  python tools/abi_map.py <depot_dir> <out.csv>
"""

import csv
import re
import struct
import sys
from collections import Counter
from pathlib import Path

import pefile
from capstone import CS_ARCH_X86, CS_MODE_32, Cs

# Addresses specific to the Steam PC build (exe timestamp 2021-11-11).
EXE_REGISTRY_OBJECT = 0xDA7520  # 'this' passed to the registration function
EXE_REGISTER_FUNC = 0xB7E6E0    # registry::Register(id, desc*)
DLL_ABI_TABLE_GLOBAL = 0x1035C308  # filled from ai::EngineInterface in rabbids_Library_start


def load_mapping(path):
    mapping = {}
    for line in open(path, encoding="latin1"):
        m = re.match(r"^(\d+)\s+(\S+)", line)
        if m:
            mapping[int(m.group(1))] = m.group(2)
    return mapping


def scan_exe_registrations(exe_path):
    """Find every registry::Register call and read the descriptor built on the stack.

    Descriptor layout (stack struct passed by pointer):
      +0x00 script wrapper (pops args from the AI interpreter stack)
      +0x04 native entry   (plain cdecl, used by the native DLL)
      +0x08 id
      +0x10 kind
      +0x14 const char* name
    """
    pe = pefile.PE(exe_path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    text = pe.sections[0]
    t0, t1 = text.VirtualAddress, text.VirtualAddress + text.Misc_VirtualSize

    def cstr(va):
        raw = img[va - base : va - base + 128].split(b"\0")[0]
        try:
            return raw.decode("ascii")
        except UnicodeDecodeError:
            return None

    regs = {}
    pattern = b"\xb9" + struct.pack("<I", EXE_REGISTRY_OBJECT) + b"\xe8"
    i = img.find(pattern, t0)
    while i != -1 and i < t1:
        rel = struct.unpack("<i", img[i + 6 : i + 10])[0]
        if base + i + 10 + rel == EXE_REGISTER_FUNC:
            # The descriptor sits at [ebp + disp] with a 32-bit displacement (lea r,[ebp+disp32]; mov
            # [ebp+disp32],imm32) when the frame is large, and with an 8-bit one (8d 45.. / c7 45 ..)
            # near the frame's top: ACT_KitMerge (0x802719, descriptor at ebp-0x74) is one of those
            leas = list(re.finditer(rb"\x8d[\x85\x8d\x95\x9d\xb5\xbd](....)|\x8d[\x45\x4d\x55\x5d\x75\x7d](.)",
                                    img[i - 48 : i], re.S))
            if leas:
                last = leas[-1]
                frame = struct.unpack("<i", last.group(1))[0] if last.group(1) else struct.unpack("<b", last.group(2))[0]
                fields = {}
                for m in re.finditer(rb"\xc7\x85(....)(....)|\xc7\x45(.)(....)", img[i - 0x300 : i], re.S):
                    if m.group(1):
                        disp, value = struct.unpack("<i", m.group(1))[0], m.group(2)
                    else:
                        disp, value = struct.unpack("<b", m.group(3))[0], m.group(4)
                    off = disp - frame
                    if 0 <= off < 0x20:
                        fields[off] = struct.unpack("<I", value)[0]
                name = cstr(fields[0x14]) if 0x14 in fields else None
                if name:
                    regs[name] = {
                        "script": fields.get(0x00),
                        "native": fields.get(0x04),
                        "kind": fields.get(0x10),
                    }
        i = img.find(pattern, i + 1)
    return regs


def scan_dll_calls(dll_path):
    """Count call sites per table index: mov reg,[table]; ... [reg + index*4]."""
    pe = pefile.PE(dll_path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    text = pe.sections[0]
    data = text.get_data()
    text_va = base + text.VirtualAddress
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    needle = struct.pack("<I", DLL_ABI_TABLE_GLOBAL)
    operand = "[0x%x]" % DLL_ABI_TABLE_GLOBAL

    counts = Counter()
    unresolved = 0
    i = data.find(needle)
    while i != -1:
        found = False
        for back in (1, 2):
            insns = list(md.disasm(data[i - back : i - back + 64], text_va + i - back))
            if not insns or insns[0].mnemonic != "mov" or operand not in insns[0].op_str:
                continue
            reg = insns[0].op_str.split(",")[0]
            for ins in insns[1:10]:
                m = re.search(r"\[%s \+ (0x[0-9a-f]+)\]" % reg, ins.op_str)
                if m:
                    counts[int(m.group(1), 16) // 4] += 1
                    found = True
                    break
                if ins.op_str.startswith(reg + ",") and ins.mnemonic in ("mov", "lea", "xor", "pop"):
                    break
            if found:
                break
        if not found:
            unresolved += 1
        i = data.find(needle, i + 1)
    return counts, unresolved


def scan_dll_interfaces(dll_path):
    """Map each engine interface requested in rabbids_Library_start to the global it is stored in.

    Pattern, repeated 44 times:
      push <name string>; ...; call [eax+0x20]; test eax,eax; je; mov eax,[eax]; mov eax,[eax+0xc]; mov [global],eax
    """
    pe = pefile.PE(dll_path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXPORT"]])
    start = next(s.address for s in pe.DIRECTORY_ENTRY_EXPORT.symbols if s.name == b"rabbids_Library_start")
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    code = pe.get_data(start, 0x800)

    interfaces = []
    last_push = None
    pending = None
    for ins in md.disasm(code, base + start):
        if ins.mnemonic == "push" and ins.op_str.startswith("0x"):
            last_push = int(ins.op_str, 16)
        elif ins.mnemonic == "call" and ins.op_str == "dword ptr [eax + 0x20]":
            pending = pe.get_data(last_push - base, 96).split(b"\0")[0].decode()
        elif pending and ins.mnemonic == "mov" and ins.op_str.startswith("dword ptr [0x") and ins.op_str.endswith(", eax"):
            interfaces.append((int(ins.op_str[11:21], 16), pending))
            pending = None
        elif ins.mnemonic == "ret":
            break
    return base + start, interfaces


def main():
    depot = Path(sys.argv[1])
    out = Path(sys.argv[2])
    dll = depot / "AInative/bin/dll/Rabbids.win32.f.dll"
    mapping = load_mapping(depot / "AIFunctionsMapping.txt")
    regs = scan_exe_registrations(depot / "ZOMBI.exe")
    calls, unresolved = scan_dll_calls(dll)

    start_va, interfaces = scan_dll_interfaces(dll)
    iface_out = out.with_name("dll_interfaces.csv")
    with open(iface_out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["global", "interface"])
        for addr, name in interfaces:
            w.writerow(["0x%08x" % addr, name])
    print(f"dll interfaces:           {len(interfaces)} (from rabbids_Library_start @ 0x{start_va:08x}) -> {iface_out}")

    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["index", "name", "exe_native", "exe_script", "kind", "dll_call_sites"])
        for idx in sorted(mapping):
            name = mapping[idx]
            r = regs.get(name, {})
            w.writerow([
                idx,
                name,
                "0x%08x" % r["native"] if r.get("native") else "",
                "0x%08x" % r["script"] if r.get("script") else "",
                r.get("kind", ""),
                calls.get(idx, 0),
            ])

    resolved = sum(1 for n in mapping.values() if n in regs)
    print(f"mapping entries:          {len(mapping)}")
    print(f"resolved in exe:          {resolved}")
    print(f"engine registrations:     {len(regs)} ({len(set(regs) - set(mapping.values()))} not in ABI)")
    print(f"dll call sites resolved:  {sum(calls.values())} ({unresolved} unresolved)")
    print(f"distinct engine fns used: {len(calls)}")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
