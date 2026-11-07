#!/usr/bin/env python3
"""Kill/loot John Doe, round-trip to M02, sleep and continue with isolated state."""

from pathlib import Path
import re
import tempfile

from check_saves import child, read_save, run, value


def main():
    with tempfile.TemporaryDirectory(prefix="zd-john-persistence-") as scratch:
        folder = Path(scratch)
        log = run(folder, "--wog", "M01M02_SafeHouseRoomSASS",
                  "--start", "-43.95,-8.5,58.024,180",
                  "--zpaf", "0x100032,10000,6,6,1,.1,1", "--loot-zombie", "3",
                  "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,6",
                  "--area-change", "M01M02_SafeHouseRoomSASS,1,10",
                  "--bed-use", "WP_LD_Trigg_REST,14", "--input", "1500 .",
                  "--every", "60", "--flow", "--player-zombie", "--inventory")
        assert "fake 1, loot 3" in log, "fixture did not spawn John Doe"
        assert re.search(r"zombie PlayerZombieSpawner.obj .* hp 0\.0 ", log), "hit did not kill him"
        assert re.search(r"player zombie loot handed over [1-9]", log), "bag not recovered"
        assert log.count("no previous survivor in this map") == 2, "record survived an area change"
        assert "save: slept at a bed" in log
        profile = read_save(folder, "ZombiU_data_0", 2)
        zombie = child(child(profile, "player"), "lastZombie")
        assert value(child(zombie, "world"), "m_value") == 0, "bed saved a stale zombie map"
        assert not child(child(zombie, "inventory"), "items").children, "bed saved stale corpse loot"
        print("ok  killed/looted John Doe: no respawn after M02 round trip; bed saves the cleared record")

        continued = run(folder, "--continue", "0", "--input", "600 .",
                        "--every", "120", "--flow", "--player-zombie")
        assert "save: continued slot 0" in continued
        assert "no previous survivor in this map" in continued
        assert "player zombie spawned at" not in continued
        assert "zombie PlayerZombieSpawner.obj" not in continued
        print("ok  fresh-process continue: no John Doe body is recreated")


if __name__ == "__main__":
    main()
