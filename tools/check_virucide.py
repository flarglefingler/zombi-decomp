#!/usr/bin/env python3
"""Check corpse extraction and the scanner's retained carrier channels."""

from pathlib import Path
import os
import re
import tempfile

from check_saves import run


def serum(folder):
    # Isolate the shipped carrier in the lab hall. The hit removes its health,
    # then Q selects its corpse callback and E fills the mashing gauge.
    log = run(folder, "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
              "--start", "-35.59,-42.89,0,270", "--zombie", "SPW_ZombieAScanner",
              "--zplace", "SPW_ZombieAScanner,-35.59,-44.25,0,90",
              "--give-item", "507,0,0", "--zpaf", "0x100032,1000,6,6,1,0.5,1",
              "--input", "64 .;1 Q;6 .;" + "1 E;1 .;" * 14 + "400 .",
              "--interact", "--inventory", "--every", "15", "--anim", "--drc", "--skin-placement", "GPE_Syringe")
    assert re.search(r'drc .*quest 0:507/0', log), "empty injector fixture did not load"
    assert 'interact prompt "Acquire Virucide"' in log
    assert re.search(r'drc .*current 30 ', log), "corpse use did not open APPMashing"
    assert re.search(r'drc .*quest 0:507/1', log), "the extraction did not award a dose"
    assert "anim act 291 " in log and "anim act 292 " in log, "extraction actions did not play"
    assert re.search(r'interact prompt "(?:LOOT)?" beh \[(?:12 3C|3C 12)\]', log.partition("anim act 292 ")[2]), "control did not return"
    # The extraction tracks keep the copy on the animated RightProp1 and
    # release it as soon as the signal window ends.
    syringe = re.findall(r"^\s*(\d+)\s+\S+ skin placement GPE_Syringe\.obj at ([^\n]+)", log, re.MULTILINE)
    assert syringe and int(syringe[0][0]) < 100 and int(syringe[-1][0]) < 350, syringe
    assert len({position for _, position in syringe}) > 5, "syringe did not move with the third-person pose"
    print("ok  Virucide: the corpse prompt fills the injector and its third-person syringe follows the extraction")


def doctor_eye(folder):
    # Enter M15's Palace state and start its shipped doctor cadaver spawner
    # without replaying the whole chase. E selects the doctor's primary action.
    log = run(folder, "--wog", "M15_PalacetoPalaceSAS1", "--mission", "validate,15,1,0",
              "--zapply", "SPW_Zombie_Doc_Cadavre", "--start", "-272.25,95.297,5,0",
              "--input", "20 .;1 . 0,225;55 .;1 E;6 .;" + "1 E;1 .;" * 19 + "100 .",
              "--interact", "--every", "10", "--anim", "--drc")
    assert "Remove Dr. Knight's Eye" in log
    assert re.search(r"drc .*current 30 ", log), "doctor corpse did not open APPMashing"
    assert "quest 15:535/1" in log, "the extraction did not award the eye"
    assert "anim act 294 " in log and "anim act 295 " in log, "the eye extraction actions did not play"
    assert re.search(r"interact prompt .* beh \[(?:12 3C|3C 12)\]", log.partition("anim act 295 ")[2]), "control did not return"
    print("ok  Doctor's eye: the shipped M15 corpse opens mashing, awards the eye and completes the extraction")


def corpse_channels(folder, preserve):
    # The initially-off command selects a channel for observation; only the scanner enables it.
    previous = os.environ.get("ZD_PC_SCANNER_CORPSES")
    os.environ["ZD_PC_SCANNER_CORPSES"] = "1" if preserve else "0"
    try:
        log = run(folder, "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
                  "--start", "-35.59,-42.89,0,270",
                  "--zplace", "SPW_ZombieAScanner,-35.59,-44.25,0,90",
                  "--give-item", "507,0,0", "--drc-level", "4,10",
                  "--zpaf", "0x100032,1000,6,6,1,.5,1",
                  "--matanim", "zombie,32,0,.5", "--input", "300 .;120 c;120 .",
                  "--every", "15", "--scanner", "--zombie", "SPW_ZombieAScanner")
    finally:
        if previous is None:
            os.environ.pop("ZD_PC_SCANNER_CORPSES", None)
        else:
            os.environ["ZD_PC_SCANNER_CORPSES"] = previous

    assert "scanner opened" in log and "scanner closed" in log
    assert re.search(r"zombie SPW_ZombieAScanner.* hp 0.0 ", log), "carrier did not die"
    closed = re.search(r"^\s*(\d+) scanner closed", log, re.M)
    assert closed, "no close frame"
    samples = [(int(frame), float(opacity)) for frame, opacity in re.findall(
        r"^\s*(\d+)\s+\S+ matanim clock [\d.]+ threshold [\d.]+ opacity ([\d.]+)", log, re.M)]
    after = [opacity for frame, opacity in samples if frame > int(closed[1]) + 30]
    assert any(opacity == 1.0 for _, opacity in samples), "scanner never enabled the corpse channel"
    if preserve:
        assert after and all(opacity == 1.0 for opacity in after), after
        print("ok  scanner PC toggle: corpse channels retain opacity 1; visible retail parity remains open")
    else:
        assert not after, "channel query still finds an active corpse layer after closing"
        print("ok  scanner cleanup divergence: no active corpse channel after closing")


def corpse_lists(folder, preserve):
    # The supermarket's spawner kills zombie after zombie (the first fixture of check_corpses.py): by the
    # scanner's opening some bodies are in the enemy manager's dead list and others in its cadaver list. With
    # the auto-injector held and empty (--give-item 507,0,0) a plain zombie's roll makes most of them carriers.
    # --scanner-channels names the list of each Virucide-lit zombie at the opening and at the closing.
    previous = os.environ.get("ZD_PC_SCANNER_CORPSES")
    os.environ["ZD_PC_SCANNER_CORPSES"] = "1" if preserve else "0"
    try:
        log = run(folder, "--wog", "M02_SupermarketEXTtoSupermarketSAS1",
                  "--start", "-29,106,0.1,180", "--local-second", "4",
                  "--zplace", "Spawn_,-26,106.665,0.08,180", "--zapply", "Spawn_",
                  "--give-item", "507,0,0", "--drc-level", "4,10",
                  "--zpaf", "0x100032,1000,6,6,1,0.3,30", "--input", "900 .;120 c;120 .",
                  "--every", "30", "--scanner-channels")
    finally:
        if previous is None:
            os.environ.pop("ZD_PC_SCANNER_CORPSES", None)
        else:
            os.environ["ZD_PC_SCANNER_CORPSES"] = previous

    def count(what, kind):
        return len(re.findall(rf"scanner virucide \S+: {what} \({kind} list\)", log))

    assert "scanner opened" in log and "scanner closed" in log
    lit = {kind: count("lit by the opening", kind) for kind in ("alive", "dead", "cadaver")}
    assert lit["dead"] > 0 and lit["cadaver"] > 0, f"the opening did not light both a dead and a cadaver carrier: {lit}"
    cleared = {kind: count("cleared by the close", kind) for kind in ("alive", "dead", "cadaver")}
    left = {kind: count("left lit by the close", kind) for kind in ("alive", "dead", "cadaver")}
    # The live list is the DLL's own close (0x101D74B0) either way. A zombie lit alive that dies while the
    # scanner is open closes from the dead list, so the totals are compared, not each list's.
    assert left["alive"] == 0, (lit, cleared, left)
    assert sum(cleared.values()) + sum(left.values()) == sum(lit.values()), (lit, cleared, left)
    if preserve:
        assert cleared["dead"] == cleared["cadaver"] == 0, (lit, cleared, left)
        assert left["dead"] > 0 and left["cadaver"] > 0, (lit, cleared, left)
        print("ok  scanner PC toggle: the DLL's close leaves the dead and cadaver carriers lit "
              f"({left['dead']} dead, {left['cadaver']} cadaver)")
    else:
        assert left["dead"] == left["cadaver"] == 0, (lit, cleared, left)
        assert cleared["dead"] > 0 and cleared["cadaver"] > 0, (lit, cleared, left)
        print("ok  scanner cleanup divergence: every carrier lit by the opening, dead and cadaver ones included, "
              f"is cleared by the close ({cleared['dead']} dead, {cleared['cadaver']} cadaver)")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-virucide-") as temp:
        scratch = Path(temp)
        serum(scratch / "serum")
        doctor_eye(scratch / "eye")
        corpse_channels(scratch / "channels", False)
        corpse_channels(scratch / "pc-channels", True)
        corpse_lists(scratch / "lists", False)
        corpse_lists(scratch / "pc-lists", True)


if __name__ == "__main__":
    main()
