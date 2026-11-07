#!/usr/bin/env python3
"""Dee's acquired pages -> objectives -> saved collection -> real doctor handoff."""
from pathlib import Path
import re
import tempfile

from check_saves import run
from check_notebook import notebook, PAGE_ENUM


def collection_args():
    args = ["--mission", "activate,18,1,0", "--mission", "validate,18,1,.1",
            "--mission", "validate,18,2,.2"]
    for objective in range(3, 9):
        args += ["--mission", f"activate,18,{objective},.3"]
    return args


def main():
    with tempfile.TemporaryDirectory(prefix="zd-dee-letters-") as scratch:
        folder = Path(scratch)
        gifts = []
        # Each shipped letter has capacityMax 1. This exercises Inventory::add,
        # notebook acquisition and the aggregate quest counter, without a HUD shortcut.
        for i in range(7):
            gifts += ["--give-item", f"{608+i},1,{60+i*30},1"]
        log = run(folder, "--wog", "M09_SafeHouseRoomSASS", "--profile", "rebirth",
                  *collection_args(), *gifts, "--drc-level", "2,10", "--bed-use", "WP_LD_Trigg_REST,5",
                  "--input", "900 .", "--missions", "--drc", "--flow", "--every", "30")
        for objective in range(3, 9):
            assert f"mission 18 objective {objective} completed" in log, objective
        activation = re.search(r"(\d+) mission 18 objective 9 activated", log)
        assert activation and int(activation[1]) == 241, activation
        assert "536/7" in log and "save: slept at a bed" in log
        assert notebook(folder / "ZombiU_data_0")[0] == [(i, PAGE_ENUM, True) for i in range(1, 8)]
        print("ok  letters 2–7 complete individually; only the seventh unlocks delivery; seven acquired pages saved")

        continued = run(folder, "--continue", "0", "--input", "180 .",
                        "--drc", "--missions", "--every", "180")
        assert "save: continued slot 0" in continued and "536/7" in continued
        # Continue restores the notebook and active delivery objective. Travel to
        # the lab; use the authored interaction rather than validating delivery.
        handoff = run(folder, "--continue", "0", "--area-change",
                      "M06_BunkerDocLabSASStoBunkerDocLab,8,1",
                      "--teleport", "3,-35.59,-42.89,0,270",
                      "--input", "220 .;1 . 0,165;60 .;3 E;1200 .",
                      "--seq", "--interact", "--drc", "--missions", "--every", "60")
        assert 'prompt "GIVE LETTERS"' in handoff
        assert "SEQSAV_M99.obj 5 complete" in handoff
        assert "mission 18 objective 9 completed" in handoff
        assert "mission 18 objective 10 activated" in handoff
        last_quest = [line for line in handoff.splitlines() if " | quest " in line][-1]
        assert "536/" not in last_quest, last_quest
        print("ok  continued collection: real drawer handoff removes seven letters and advances to the Safe House return")


if __name__ == "__main__":
    main()
