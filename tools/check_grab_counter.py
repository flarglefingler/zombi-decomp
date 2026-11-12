#!/usr/bin/env python3
"""Check PC counters and the crouch-area and ladder grab interactions."""

import re
import os
from pathlib import Path
import tempfile

from check_saves import run


def counter(folder, crawler):
    # A shin hit turns the same shipped roamer into a crawler. Its counter
    # window opens later, after the crawl to the player and the paired entry.
    hit = ("--zpaf", "0x100,150,1,1,2,0.5,1") if crawler else ()
    # The prompt is up for about 100 frames (the counter window); the press is 20 frames into it. The roamer's
    # arrival and its choice between the punch and the grab ride on the run's random draws (on the ragdolls'
    # physics too: the CCD pass moved the dead zombies of the Safe House, prompt 417 / 922, was 503 / 1040). The
    # first-person puppet's base reset (0x10276570, its vtable's vt+0x10) gives it the category tree, so its
    # generic actions resolve through the parents and the arms play one more action (38) at the start, whose
    # pick steps the generator once more (PuppetActions::pick): the draws shifted by one. With seed 0 the
    # roamer then arrives at 527 and the crawler only punches, never grabs (no counter prompt in 2,400
    # frames, the player dead by its punches: the punch-or-grab choice is a draw, zombies.md 4.4). Seed 1:
    # prompt 318 / 714.
    before_press = 734 if crawler else 338
    return run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
               "--start", "3.99,5,55.5,-90", "--give-item", "507,1,1", *hit, "--local-second", "1",
               "--input", f"{before_press} .;1 LMB;510 .", "--every", "15",
               "--zombie", "Roaming_00", "--melee", "--drc", "--hud")


def expect_actions(log, *actions):
    for action in actions:
        _, found, log = log.partition(f"anim act {action} ")
        assert found, f"missing paired player action {action}"
    return log


def crouch_grab(folder):
    log = run(folder, "--wog", "M01M02_SafeHouseRoomToSUB", "--start", "-5.2,18.268,55.6,0",
              "--zplace", "Roaming_00,-6.1,18.27,55.6,0", "--zombie", "Roaming_00", "--omniscient", "Roaming_00",
              "--local-second", "37", "--input", "30 .;2 E;130 .;60 W;450 .", "--zpaf", "0x100,1000,1,6,7.1,0,1", "--every", "5",
              "--interact", "--anim", "--flow", "--hud")
    assert 'prompt "CROUCH IN"' in log and "beh 0x52" in log
    after = expect_actions(log, 400, 401, 402)
    assert "displayDeadCampaignScreenEvent" not in log, "first crouch-area struggle killed the player"
    assert re.search(r"beh \[(?![^\]]*3D)[^\]]*12[^\]]*\]", after), "crouch-area grab did not release the player"
    print("ok  Crouch-area grab: entry, struggle and push-off; first completed struggle is nonlethal")


def tower_grab(folder):
    log = run(folder, "--wog", "M10_TowerBeachtoTowerCastleInterior",
              "--start", "-211.809,-66.940,-20,91.1", "--input", "30 .;2 E;300 W;150 .",
              "--zpaf", "0x100,1000,1,6,6.1,0,1", "--every", "15", "--zombie", "SleeperTraitor_002_Grab",
              "--interact", "--anim", "--melee", "--flow")
    after = expect_actions(log, 400, 401, 402)
    assert "displayDeadCampaignScreenEvent" not in log and "dead 1 heart" not in log
    assert "anim act 403 " not in log, "Tower struggle selected the bite"
    heights = [float(z) for z in re.findall(
        r"zombie LD_SPW_SleeperTraitor_002_Grab.obj st 0 at [-\d.]+,[-\d.]+,([-\d.]+)", log)]
    assert heights and all(abs(z + 20) < 0.02 for z in heights), heights
    assert re.search(r"melee hp 100.000/100.0 dead 0 .*beh \[(?![^\]]*3D)[^\]]*12[^\]]*\]", after)
    print("ok  Tower catacomb grab: nonlethal push-off, zombie stays at floor height, control restored")


def ladder_grab(folder, top):
    spawner = "Spawn_Mission2_BackgroundZombi01"
    start = "-27.2,106.665,4.05,180" if top else "-29.03,106.65,0.08,0"
    zombie = "-26.3,106.45,4.05,180" if top else "-30.05,106.45,0.08,0"
    inputs = "30 .;2 E;850 ." if top else "30 .;2 E;85 .;100 W;600 ."
    log = run(folder, "--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--start", start,
              "--zplace", f"{spawner},{zombie}", "--zapply", spawner, "--zombie", spawner, "--omniscient", spawner,
              "--input", inputs, "--every", "10", "--interact", "--anim")
    assert 'prompt "USE LADDER"' in log and "beh 0x5C" in log
    after = expect_actions(log, 321, 415, 416, 417) if top else expect_actions(log, 310, 420, 421, 422)
    assert re.search(r"beh \[(?:3C 12|12 3C)\]", after), "ladder grab did not return control"
    assert "5C" not in "\n".join(line for line in log.splitlines()[-5:] if "brain " in line), "zombie remained in the grab"
    print(f"ok  Ladder grab from {'above' if top else 'below'}: all three pairs play and the player is released")


def ladder_middle(folder):
    # The second zombie starts far enough away for the player to reach the middle
    # of the ladder before they are within grabbing distance.
    spawner = "Spawn_Mission2_BackgroundZombi05"
    log = run(folder, "--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--start", "-29.03,106.65,0.08,0",
              "--zplace", f"{spawner},-34.6,106.66,0.08,0", "--zapply", spawner,
              "--zombie", spawner, "--omniscient", spawner, "--zevolved", spawner,
              "--input", "5 .;2 E;180 W;540 .", "--every", "10", "--interact", "--anim", "--melee")
    assert "beh 0x5C" in log
    after = expect_actions(log, 310, 425, 426, 427)
    assert re.search(r"melee hp 100\.000/100.0 dead 0 .*beh \[(?:3C 12|12 3C)\]", after), "short fall did not release the player"
    print("ok  Mid-ladder grab: both actors fall and the short drop releases the player unharmed")


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-grab-counter-") as temp:
        folder = Path(temp)
        for crawler, prompt in ((False, "USE VIRUCIDE SHOT"), (True, "COUNTER")):
            log = counter(folder / prompt.lower().replace(" ", "-"), crawler)
            assert f'displayActiveText2Event("1", "{prompt}"' in log
            assert re.search(r"zombie .*Roaming_00.* st 1 at", log), "counter did not kill the zombie"
            assert "dead 1 heart" not in log, "counter killed the player"
            assert "quest 0:507/1" in log, "injector fixture did not load"
            assert ("quest 0:507/0" in log) != crawler, "incorrect Virucide dose consumption"
            print(f"ok  {prompt}: player survives and zombie dies. Injector dose {'kept' if crawler else 'used'}.")

        crouch_grab(folder / "crouch")
        tower_grab(folder / "tower")
        ladder_grab(folder / "top", True)
        ladder_grab(folder / "bottom", False)
        ladder_middle(folder / "middle")


if __name__ == "__main__":
    main()
