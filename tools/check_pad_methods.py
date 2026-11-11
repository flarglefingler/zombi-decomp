#!/usr/bin/env python3
"""The GamePad (DRC) script methods no object calls (docs/gameplay/pad_upgrades.md 2.1), called by hand.

No shipped object names Test_ObjectIsScannerFocused, Test_BlueLightEnter, Test_BlueLightExit,
Test_DRCApplicationActive, Test_DRCIsPressedByPlayer or Exec_ActivatorEventDRCUnlockDoorPlaceholder, so the data
cannot say what they return. They are registered as the DLL registers them (0x10036F60, 0x10027890) and called
through `--call` (the SCR stock an ai::Trigger passes, 0x6688B0) on the Triggers kit objects in the Supermarket's
scanner run (pad level 2, the scanner raised at frame 88 and lowered at 380):

  Test_BlueLightEnter / Exit   the DRC manager's +0x6E0 bits 22 / 23 (0x100302D0, 0x100302F0): 1 only in the frame
                               the scanner's look turns on (88) / off (381), else 0
  Test_DRCApplicationActive    the manager's current application (+0x658) is the second word (0x10030770): 18
                               while the scanner is up and not 12 or 19; the first word (the player) is not read
  Test_ObjectIsScannerFocused  the object's scanner pickable's +0xC2 (0x10032B30): the Prepper door, once the
                               scanner's crosshair is on it; 0 with no object and after the scanner closes
  Test_DRCIsPressedByPlayer    the io interface's just-released test on the Xbox pad with mask 1
                               (0x100307D0): 0 with no pad, and 0 for a player slot that is not in use
  Exec_ActivatorEventDRCUnlockDoorPlaceholder
                               opens application 6 (0x102AC4B0(6, 1)), which no table entry holds (the DLL's next
                               step writes through the null entry: known-bugs 236); the manager's current is 6

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
from pathlib import Path
import re
import tempfile

from check_saves import run

SCANNER = ["--wog", "M02_SupermarketSAS1", "--teleport", "0.3,-130.0,61.0,-4.2,90",
           "--input", "60 .;40 c;3 c 0,-10;257 c;300 .", "--every", "600", "--scanner", "--doors", "--drc-level", "2,10"]
TEST = "Dominapse_TrigTest,sharedLib::TriggerTest,0"
EXEC = "Dominapse_TrigExec,sharedLib::TriggerExec,0"
DOOR = "GPE_Door_PrepperDoor($EFD)"
OPENED, CLOSED = 88, 380  # the scanner raised / lowered (tools/check_pad_upgrades.py gates)

CALL = re.compile(r"^\s*(\d+)\s+[\d.]+ call \S+ \S+\[\d+\]\.(\w+)\((\d+)\) -> (-?\d+)", re.M)


def at(frame, target, method, arg):
    return ["--call", f"{target},{method},{arg},{frame / 60:.6f}"]


def results(log):
    """{(frame, method, ordinal): result}: calls of one frame in the order they were made"""
    out, seen = {}, {}
    for f, m, _a, r in CALL.findall(log):
        n = seen[(f, m)] = seen.get((f, m), 0) + 1
        out[(int(f), m, n)] = int(r)
    return out


def main():
    calls = []
    # A call at each frame of interest. The player word (first) is 0, 5 or 9: it is never read
    for f in (30, 87, 88, 89, 90, 200, 379, 380, 381, 382, 420):
        calls += at(f, TEST, "Test_BlueLightEnter", "0") + at(f, TEST, "Test_BlueLightExit", "0")
    for f in (30, 200, 400):
        for application in (12, 18, 19):
            calls += at(f, TEST, "Test_DRCApplicationActive", f"{f % 7}:{application}")
    for f in (30, 103, 110, 400):
        calls += at(f, TEST, "Test_ObjectIsScannerFocused", f"0@{DOOR}")
    calls += at(110, TEST, "Test_ObjectIsScannerFocused", "0")  # no object named
    for f in (30, 200):
        calls += at(f, TEST, "Test_DRCIsPressedByPlayer", "0") + at(f, TEST, "Test_DRCIsPressedByPlayer", "2")
    # The placeholder at 430: current -1 (nothing open) becomes 6
    calls += at(425, TEST, "Test_DRCApplicationActive", "0:6") + at(430, EXEC, "Exec_ActivatorEventDRCUnlockDoorPlaceholder", "0")
    calls += at(435, TEST, "Test_DRCApplicationActive", "0:6") + at(435, TEST, "Test_DRCApplicationActive", "0:18")
    calls += at(500, TEST, "Test_DRCApplicationActive", "0:6")
    with tempfile.TemporaryDirectory(prefix="zd-pad-methods-") as scratch:
        log = run(Path(scratch), *SCANNER, *calls)
    r = results(log)
    assert re.search(rf"^\s*{OPENED} scanner opened", log, re.M), "the scanner did not open at 88"
    assert re.search(rf"^\s*{CLOSED} scanner closed", log, re.M), "the scanner did not close at 380"
    assert not [k for k, v in r.items() if v < 0], f"a call failed: {[(k, v) for k, v in r.items() if v < 0]}"

    def get(frame, method, ordinal=1):
        return r[(frame, method, ordinal)]

    enter = {f: get(f, "Test_BlueLightEnter") for f in (30, 87, 88, 89, 90, 200, 379, 380, 381, 382, 420)}
    exit_ = {f: get(f, "Test_BlueLightExit") for f in enter}
    assert [f for f, v in enter.items() if v] == [88], f"Test_BlueLightEnter: {enter}"
    assert [f for f, v in exit_.items() if v] == [381], f"Test_BlueLightExit: {exit_}"
    print("ok  Test_BlueLightEnter is true only in the frame the scanner's look turns on (88), Test_BlueLightExit "
          "only in the frame after it turns off (381)")

    for f, expected in ((30, None), (200, 18), (400, None)):
        got = {a: get(f, "Test_DRCApplicationActive", i + 1) for i, a in enumerate((12, 18, 19))}
        assert got == {a: int(a == expected) for a in (12, 18, 19)}, f"Test_DRCApplicationActive at {f}: {got}"
    print("ok  Test_DRCApplicationActive is the manager's current application (18 while the scanner is up, none "
          "before and after); the player word is not read")

    focused = {f: get(f, "Test_ObjectIsScannerFocused") for f in (30, 103, 110, 400)}
    assert focused == {30: 0, 103: 0, 110: 1, 400: 0}, f"Test_ObjectIsScannerFocused: {focused}"
    assert get(110, "Test_ObjectIsScannerFocused", 2) == 0, "Test_ObjectIsScannerFocused with no object"
    print("ok  Test_ObjectIsScannerFocused is true while the scanner's crosshair is on the Prepper door (focus "
          "at 104), false before, after and with no object named")

    pressed = [get(f, "Test_DRCIsPressedByPlayer", n) for f in (30, 200) for n in (1, 2)]
    assert pressed == [0, 0, 0, 0], f"Test_DRCIsPressedByPlayer: {pressed}"
    print("ok  Test_DRCIsPressedByPlayer is false (no pad's button released; a player slot not in use)")

    placeholder = [get(425, "Test_DRCApplicationActive"), get(435, "Test_DRCApplicationActive", 1),
                   get(435, "Test_DRCApplicationActive", 2), get(500, "Test_DRCApplicationActive")]
    assert placeholder == [0, 1, 0, 1], f"the placeholder: {placeholder}"
    assert get(430, "Exec_ActivatorEventDRCUnlockDoorPlaceholder") == 0
    print("ok  Exec_ActivatorEventDRCUnlockDoorPlaceholder: application 6 becomes the current one (nothing opens "
          "after it) and the run goes on")


if __name__ == "__main__":
    main()
