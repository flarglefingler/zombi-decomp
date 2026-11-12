#!/usr/bin/env python3
"""The gamecode's sound classes and fields the shipped data never reaches (docs/sound_audit/gaps.md, area D: SA-017,
SA-018, SA-028, SA-029, SA-030, SA-034).

Each row of the audit that names code of the DLL which the engine does not mirror is closed by what the data and the
DLL's own code show, and this check keeps the proof:

* SA-017: `rabbids::CameraControlTV` (the class whose vtable slot 7, 0x102510F0, stops the sound at +0x30) has a class
  file and no instance; the enemy manager's two sound handles (+0x27C, +0x280) are only ever set to -1 (the manager's
  code stores nothing else there), so its start and destructor stop nothing.
* SA-018: `rabbids::Chill_Effect` (the delays `m_chill_SND_Play_Delai` / `_Stop_Delai`) has a class file and no
  instance; `rabbids::ChillManager` has its one instance, whose only field is a debug flag, and its start works over
  the engine's object list 4, which no object is in (`m_ListFlagInit` bit 0x10 on none of the objects) and which the DLL
  never fills (no call of OBJ_ListSet).
* SA-028: the 237 `GPE_Raven` instances name the two stock impact effects or none, and those hold no sound.
* SA-029: the action kit components that hand their sound signals to the sound system (header flag 0x10000) are the
  crows' and the rats' (227 of 361 files); no track list of theirs has two signals of one sound overlapping.
* SA-030: every set of play mode 7 (a voice per language) plays English from slot 0, and the ones without a slot-0 wave
  are the dialogue parents (no files) and one line that exists in another language only.
* SA-034: the fields named in the audit's list are not read by any code (`m_Footstep_StepDistBySpeed`), empty in the data
  (`m_EndScreenSFX`), or leftovers the class no longer registers (`m_Sfx_FeverImpact_*`, `m_KeepDialogAtTheEnd`,
  `SkipMusic`, a developer class).

Uses the installed game Data and the engine's zd_sound; nothing enters the repo.
"""

import collections
import csv
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

from check_saves import DATA, ROOT

sys.path.insert(0, str(ROOT / "tools"))
import data_census as census  # noqa: E402
import pefile  # noqa: E402
from capstone import CS_ARCH_X86, CS_MODE_32, Cs  # noqa: E402
from zombi import obj, reflection  # noqa: E402
from zombi.animation import parse_track_list  # noqa: E402
from zombi.bfz import BfzLibrary  # noqa: E402
from zombi.resource import Resource  # noqa: E402

DEPOT = DATA.parent
DLL = DEPOT / "AInative/bin/dll/Rabbids.win32.f.dll"
SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))
hash_of = reflection.name_hash


def disassemble():
    """The DLL's code as (address, text) lines, undecodable bytes skipped."""
    pe = pefile.PE(str(DLL), fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    section = next(s for s in pe.sections if s.Name.rstrip(b"\0") == b".text")
    code = section.get_data()
    start = base + section.VirtualAddress
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    lines, offset = [], 0
    while offset < len(code):
        for ins in md.disasm(code[offset:], start + offset):
            lines.append((ins.address, f"{ins.mnemonic} {ins.op_str}"))
            offset = ins.address + ins.size - start
        offset += 1
    return lines


def table_slot(name):
    """The byte offset of an AI function table entry (data/abi_map.csv: index, name, ...)."""
    with open(ROOT / "data/abi_map.csv") as f:
        for row in csv.reader(f):
            if len(row) > 1 and row[1] == name:
                return int(row[0]) * 4
    raise KeyError(name)


def reflx_census(lib, seen_names):
    """name -> {class or field hash: [files holding it as raw bytes]}, over every .reflx and .rflxi."""
    patterns = {n: struct.pack("<I", hash_of(n)) for n in seen_names}
    found = collections.defaultdict(list)
    files = {}
    seen = set()
    for archive in lib.archives:
        for entry in archive.entries:
            if entry.key in seen:
                continue
            seen.add(entry.key)
            files[entry.key] = (archive, entry)
            if not entry.name.lower().endswith((".reflx", ".rflxi")):
                continue
            data = archive.read(entry)
            for name, pattern in patterns.items():
                if pattern in data:
                    found[name].append(entry.name)
    return found, files


def parse_data(data):
    s1, _s1b, s2 = struct.unpack_from("<3I", data, 0)
    return reflection.parse(Resource(data[:0x20 + s1 + s2]).data)


def instance(lib_files, name):
    archive, entry = next(v for v in lib_files.values() if v[1].name == name)
    return parse_data(archive.read(entry))


def main():
    lib = BfzLibrary(str(DATA))
    names = ["rabbids::CameraControlTV", "rabbids::Chill_Effect", "rabbids::ChillManager", "test::HerrBean",
             "rabbids::DialogManager::DialogCineParam", "m_KeepDialogAtTheEnd", "SkipMusic",
             "rabbids::SFXManager::WeaponFeverSFX", "m_chill_SND_Play_Delai", "rabbids::GPE_Raven"]
    found, files = reflx_census(lib, names)

    # --- SA-017, SA-018: classes with a class file (.rflxi) and no instance (.reflx)
    for cls, rflxi in (("rabbids::CameraControlTV", "rabbids_CameraControlTV.rflxi"),
                       ("rabbids::Chill_Effect", "rabbids_Chill_Effect.rflxi"),
                       ("test::HerrBean", "test_HerrBean.rflxi")):
        assert found[cls] == [rflxi], (cls, found[cls])
    assert sorted(found["rabbids::ChillManager"]) == ["Mng_Chill.reflx", "rabbids_ChillManager.rflxi"], found
    assert found["m_chill_SND_Play_Delai"] == ["rabbids_Chill_Effect.rflxi"], found["m_chill_SND_Play_Delai"]
    chill = instance(files, "Mng_Chill.reflx")[0]
    own = [c for c in chill.children if not c.is_base_class]
    assert own == [], "the ChillManager's instance holds a field"
    defaults = instance(files, "rabbids_ChillManager.rflxi")[0]
    assert [(c.hash, c.value) for c in defaults.children if not c.is_base_class] == [(hash_of("m_display_DBG"), 0)]
    print("ok  CameraControlTV, Chill_Effect and the developer class HerrBean have a class file and no instance; "
          "ChillManager's one instance holds no field and its class default is a cleared debug flag")

    # --- SA-018: the object list 4 (m_ListFlagInit bit 0x10) is empty
    lists = collections.Counter()
    objects = 0
    for key, (archive, entry) in files.items():
        if entry.name.lower().endswith(".obj"):
            try:
                lists[obj.parse(archive.read(entry)).list_flag_init] += 1
                objects += 1
            except Exception:
                pass
    assert objects > 40000 and not any(flags & 0x10 for flags in lists), lists
    print(f"ok  no object of {objects:,} is in the engine's object list 4 (m_ListFlagInit bit 0x10): the chill manager "
          f"has nothing to work over ({dict(sorted(lists.items()))})")

    # --- the DLL's code
    code = disassemble()
    slot = table_slot("OBJ_ListSet")
    # (the DLL loads the table's pointer from 0x1035C308, then the entry, then calls it: `mov eax, [0x1035c308]`,
    # `mov eax, [eax + slot]`, `call eax`; a sanity count: the same walk finds the sound natives' calls)
    def table_loads(offset):
        return [a for (_, before), (a, text) in zip(code, code[1:])
                if before == "mov eax, dword ptr [0x1035c308]" and re.fullmatch(rf"mov e.., dword ptr \[eax \+ {hex(offset)}\]", text)]

    calls = table_loads(slot)
    assert not calls, [hex(a) for a in calls]
    assert len(table_loads(table_slot("SND_InstanceStop"))) >= 10
    print(f"ok  the DLL never calls OBJ_ListSet (table slot {hex(slot)}), so list 4 stays empty")

    manager = [(a, t) for a, t in code if 0x10290000 <= a < 0x10293800 and re.search(r"\+ 0x2(7c|80)\]", t)]
    stores = [(hex(a), t) for a, t in manager if t.startswith("mov dword ptr") and not t.endswith("0xffffffff")]
    assert manager and not stores, stores
    print(f"ok  the enemy manager's code touches its two sound handles (+0x27C, +0x280) {len(manager)} times, only to "
          "set them to -1, stop them (start, destructor) or read them: nothing plays them")

    reads = sorted(a for a, t in code if a < 0x101F0000 and "+ 0x89c]" in t)
    assert reads == [0x100D94AF], [hex(a) for a in reads]
    print("ok  m_Footstep_StepDistBySpeed (PlayableActor +0x89C) is read by no code: only the constructor clears it")

    # --- SA-034: the fields that are empty or no longer registered
    pc_actor = instance(files, "PC_Actor.reflx")[0]
    assert pc_actor.get("m_Footstep_StepDistBySpeed").value != 0, "the player's curve key is empty"
    game = instance(files, "Mng_Game.reflx")[0]
    assert game.get("m_EndScreenSFX").value == 0
    game_default = instance(files, "rabbids_GameManager.rflxi")[0]
    assert game_default.get("m_EndScreenSFX").value != 0
    print("ok  m_EndScreenSFX is cleared in the game manager's one instance (the class default names an object)")
    sfx = instance(files, "Mng_SFX.reflx")[0]
    fever = [c for c in sfx.children if c.children and c.children[0].hash == hash_of("rabbids::SFXManager::WeaponFeverSFX")]
    assert len(fever) == 6
    unnamed = reflection.Names(str(DEPOT / "ZOMBI.exe"), str(DLL))
    assert all(unnamed(c.hash) == "%08X" % c.hash for c in fever), "a fever field has a name in the binaries"
    assert "rabbids_SFXManager.rflxi" not in found["rabbids::SFXManager::WeaponFeverSFX"]
    print("ok  the six WeaponFeverSFX fields of the SFX manager's instance (m_Sfx_FeverImpact_Gen / _Freaks) have no "
          "name in the exe or the DLL and are not in the class file: leftovers the manager no longer registers")
    assert not found["m_KeepDialogAtTheEnd"] and not found["rabbids::DialogManager::DialogCineParam"]
    assert not found["SkipMusic"]
    print("ok  m_KeepDialogAtTheEnd (Exec_PlayCineDialog's parameter, which its function does not read) and SkipMusic "
          "(a method of the developer class test::HerrBean) are in no shipped file")

    # --- SA-028: the ravens' and rats' impact effects
    root = hash_of("rabbids::GPE_Raven")
    pairs, count = collections.Counter(), 0
    for key, (archive, entry) in files.items():
        if not entry.name.lower().endswith(".reflx"):
            continue
        data = archive.read(entry)
        if struct.pack("<I", root) not in data[:64]:
            continue
        for node in parse_data(data):
            if node.hash == root:
                count += 1
                raven, rat = node.get("m_VFX_Impact_Raven"), node.get("m_VFX_Impact_Rat")
                pairs[(raven.value if raven else 0, rat.value if rat else 0)] += 1
    assert count == 237 and set(pairs) <= {(0, 0), (0x06D103AA, 0x5800BAAB)}, (count, pairs)
    by_key = {key: (archive, entry) for key, (archive, entry) in files.items()}
    for impact in (0x06D103AA, 0x5800BAAB):
        archive, entry = by_key[impact]
        roles = sorted(ref.role for ref in obj.parse(archive.read(entry)).refs)
        assert roles == [10, 69], (entry.name, roles)  # a particle system and an AI, no sound kit (role 22)
    print("ok  237 GPE_Raven instances: the two stock impact effects (VFX_Impact_Generic_Crow / _Rat: a particle system "
          "and an AI, no sound kit) or none")

    # --- SA-029: who hands sound signals to the sound system, and what they could overlap
    seen, flagged, other = set(), 0, []
    for key, (archive, entry) in files.items():
        if not entry.name.lower().endswith(".obj"):
            continue
        for ref in obj.parse(archive.read(entry)).refs:
            if ref.role != 15 or ref.key in seen:
                continue
            seen.add(ref.key)
            found_kit = files.get(ref.key)
            if not found_kit:
                continue
            flags = census.header_flags(Resource(found_kit[0].read(found_kit[1])).data)
            if flags and flags & 0x10000:
                flagged += 1
                if not re.match(r"(Cine_ChSpe_Raven|PFB_Cn_Rat)", entry.name):
                    other.append(entry.name)
    assert flagged == 227 and not other, (flagged, other[:3])
    overlapping = []
    for key, (archive, entry) in files.items():
        if not entry.name.lower().endswith(".trl"):
            continue
        try:
            tracks = parse_track_list(archive.read(entry))
        except Exception:
            continue
        sounds = collections.defaultdict(list)
        for _list_id, signals in tracks.signals:
            for signal in signals:
                if signal.type == 1:
                    sounds[signal.payload[:3]].append((signal.time, signal.time + signal.length))
        for spans in sounds.values():
            spans.sort()
            if any(b[0] < a[1] for a, b in zip(spans, spans[1:])):
                overlapping.append(entry.name)
    assert len(overlapping) == 7 and all(n.startswith("ZMB_") for n in overlapping), overlapping
    print("ok  227 action kits hand their sound signals to the sound system, all of them crows' and rats'; none of their "
          "track lists has two signals of one sound overlapping (the 7 that do are zombies', played by the gamecode)")

    # --- SA-030: the language slot
    result = subprocess.run([str(SOUND), str(DATA), "--scan-voice-slots"], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace")
    assert result.returncode == 0, result.stderr
    out = result.stdout
    assert "play mode 7: 877 sets, 865 with a slot-0 (English) wave, 12 without" in out, out[-600:]
    missing = re.findall(r"^no English: (\S+), files in slots:(.*)$", out, re.M)
    parents = [n for n, slots in missing if n.startswith("DIAL_") and n.endswith("_Mod.set") and slots == " none"]
    assert len(parents) == 11 and [(n, s) for n, s in missing if n not in parents] == [
        ("VO_ACT2_M12_FD_47_PREP_DRC_0008469.set", " 5")], missing
    print("ok  877 voice sets play English from slot 0: 865 have the wave, 11 are dialogue parents without files and one "
          "line exists in slot 5 only")


if __name__ == "__main__":
    main()
