#!/usr/bin/env python3
"""Corpse lifecycle: overflow, material decay, ragdoll accounting and survivor loot."""

from pathlib import Path
import re
import struct
import tempfile

from check_saves import child, read_save, run, value


def overflow(folder):
    # 3,000 frames: the last ragdoll falls asleep at frame 2,580 (it did before frame 1,800 until the first-person
    # puppet's base reset shifted the run's draws by one, 2026-11-11: another body falls another way)
    log = run(folder, "--wog", "M02_SupermarketEXTtoSupermarketSAS1",
              "--start", "-29,106,0.1,180", "--local-second", "4",
              "--zplace", "Spawn_,-26,106.665,0.08,180", "--zapply", "Spawn_",
              "--zpaf", "0x100032,1000,6,6,1,0.3,30", "--input", "3000 .",
              "--every", "30", "--corpses", "--gore")
    rows = [line for line in log.splitlines() if " corpse " in line]
    decays = [line for line in rows if "decaying 1" in line]
    assert decays, "overflow corpses did not decay"
    assert "VFX_Zombies_Generic_Desintegration" in log, "decay FX missing"
    assert any(re.search(r"material [0-9.]+/1.000/", line) for line in decays), "opacity never reaches 1"
    assert all("released 1" in line for line in decays), "unreleased corpse decayed"
    assert all("keep 0" in line for line in decays), "authored keep-cadaver corpse decayed"
    final_frame = max(int(line.split()[0]) for line in rows)
    final = [line for line in rows if int(line.split()[0]) == final_frame]
    assert all("awake 0/5" in line and "cadavers 8" in line for line in final), final
    assert any("keep 1" in line for line in final), "authored retained bodies vanished"
    assert all("decaying 0" in line and "released 0" in line for line in final), final
    # The tool walks live actor objects, including those their spawners dropped on death.
    first_decay = min(int(line.split()[0]) for line in decays)
    last_decay = max(int(line.split()[0]) for line in decays)
    assert first_decay + 7 * 60 <= final_frame and last_decay < final_frame
    print("ok  overflow: putrefaction and FX, removal, eight cadavers retained, authored keep bodies, awake 0/5")


def former_survivor(folder):
    run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--start", "-83.3,-6.8,57.913,270",
        "--give", "WPN_HandGunBrowningMP_Entity,6,9", "--input", "500 .;2 Enter;175 .",
        "--paf", "0x1008001,1000,2", "--paf-count", "1", "--flow")
    profile = read_save(folder, "ZombiU_data_0", 2)
    # Skip only the unrelated wake-up presentation in this fixture; keep the actual DNA,
    # death record, inventory and spawn, recomputing the STMF checksum after the byte edit.
    field = child(child(child(profile, "player"), "state"), "newCharacter")
    path = folder / "ZombiU_data_0"
    raw = bytearray(path.read_bytes())
    raw[field.off] = 0
    struct.pack_into("<I", raw, 4, sum(struct.unpack_from(f"<{(len(raw)-16)//4}I", raw, 16)) & 0xFFFFFFFF)
    path.write_bytes(raw)
    log = run(folder, "--continue", "0", "--start", "-83.3,-5.2,57.913,270",
              "--zpaf", "0x100032,400,6,6,0.8,1,1", "--input", "1500 .",
              "--loot-zombie", "12", "--every", "60", "--corpses", "--player-zombie",
              "--teleport", "17,-83.3,-6.8,57.913,270", "--bed-use", "WP_LD_Trigg_REST,18", "--flow")
    rows = [line for line in log.splitlines() if " corpse Casual_Third_Z0_M_Reg_TEST" in line]
    before = [line for line in rows if 6 <= float(line.split()[1]) <= 11]
    after = [line for line in rows if 13 <= float(line.split()[1]) <= 16]
    assert before and all("dead 0.000" in line and "keep 0" in line for line in before), before
    assert after and all(float(line.split(" dead ")[1].split()[0]) > 0 for line in after), after
    assert "save: slept at a bed" in log, "cleared record not saved"
    player = child(read_save(folder, "ZombiU_data_0", 2), "player")
    zombie = child(player, "lastZombie")
    assert value(child(zombie, "world"), "m_value") == 0
    assert not child(child(zombie, "inventory"), "items").children
    assert value(zombie, "ScoreWhenDead") == 0
    assert value(child(player, "zombifiedMapId"), "m_value") == 0
    assert value(player, "zombifiedWog") == 0
    continued = run(folder, "--continue", "0", "--input", "60 .", "--player-zombie", "--flow")
    assert "player-zombie 1 " not in continued, "killed former survivor respawned after continue"
    print("ok  former survivor: clock waits for loot; kill clears location/inventory/score and survives save/continue")


def proximity_sound(folder):
    log = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
              "--start", "40,40,55.5,90", "--teleport", "2,4.1,-0.9,55.5,90",
              "--teleport", "5,40,40,55.5,90", "--teleport", "14,4.1,-0.9,55.5,90",
              "--input", "1020 .", "--every", "60", "--sound",
              "--sound-watch", "Zmb_Gen_Sfx_Flys_X05.set")
    rows = {int(frame): int(count) for frame, count in re.findall(
        r"^\s*(\d+)\s+\S+ sound watch Zmb_Gen_Sfx_Flys_X05.set live (\d+)$", log, re.M)}
    assert rows[60] == 0 and rows[240] > 0 and rows[720] == 0 and rows[960] == 1, rows
    assert "Amb_Sfx_Animal_FlyX05_" in log, "kit item 6 did not produce a decoded fly voice"
    print("ok  corpse proximity sound: starts near, stops far, restarts on return without duplicate loops")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-corpses-") as temp:
        folder = Path(temp)
        overflow(folder / "overflow")
        former_survivor(folder / "survivor")
        proximity_sound(folder / "sound")


if __name__ == "__main__":
    main()
