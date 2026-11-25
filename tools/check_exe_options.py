#!/usr/bin/env python3
"""The exe's launch options on the command line of the real program (docs/formats/engine_options.md, 4).

`zd_dump --check-exe-options` (regress case exe_options) checks the parser; this checks that its result reaches what reads it:
 * /Region:JP on the command line, or ZD_REGION=JP, makes the gamecode's Test_IsJapanVersion answer 1 (the boot
   environment's territory, bootEnvironment::Interface vt+0x14 / vt+0x18, 0x607F40); without it, or with /Region:EU,
   it answers 0 as the PC does; the command line wins over the alias;
 * /RagdollMaxCount:2 caps the ragdoll slots at 2 (0x645530), ZD_EXE_FLAGS=/RagdollMaxCount:4 at 4, and the command line
   wins; a bare /RagdollMaxCount is 0;
 * the windowed boot checks AIFunctionsMapping.txt beside the Data folder against the compiled table: a different index is
   one [AI]WAR9006 line and the boot goes on, no file is silent;
 * an option the port accepts and does not act on is named once in an Info line of the windowed boot, and only there:
   the headless mode and a launch with no such option say nothing.
The save and config folders are isolated by the caller (tools/regress.sh); nothing is written into the repository."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")

TIMEOUT_SECONDS = 300
ALIASES = ("ZD_REGION", "ZD_EXE_FLAGS", "ZD_NO_SOUND")
INFO_PREFIX = "exe options accepted and not acted on in this port: "


def run(args, env=None):
    environment = {k: v for k, v in os.environ.items() if k not in ALIASES}
    environment.update(env or {})
    return subprocess.run([str(ZOMBI), *args], env=environment, text=True, errors="backslashreplace",
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=TIMEOUT_SECONDS)


def japan(extra=(), env=None):
    """Test_IsJapanVersion's answer in the Nursery (the headless run of check_script_methods.py)."""
    result = run(["--headless", DATA, "--wog", "M12_NurserytoNurserySAS1", "--eval-triggers", "SEQ_Japon_NoCharnier,0.5,1",
                  "--input", "30 .", "--every", "1000", *extra], {"ZD_TRIGGER_TRACE": "Test_IsJapanVersion", **(env or {})})
    assert result.returncode == 0, result.stderr[-2000:]
    answers = re.findall(r"Test_IsJapanVersion\s.*->\s(-?\d+)$", result.stderr, re.M)
    assert answers, result.stderr[-1000:]
    return int(answers[0])


def ragdoll_cap(extra=(), env=None):
    """The `awake 0/N` cap the ragdoll slots print (the headless run of check_debug_features.py)."""
    result = run(["--headless", DATA, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--input", "30 .",
                  "--ragdoll-slots", "--every", "100", *extra], env)
    assert result.returncode == 0, result.stderr[-2000:]
    caps = set(re.findall(r" awake 0/(\d+):", result.stdout))
    assert len(caps) == 1, (caps, result.stdout[-500:])
    return int(caps.pop())


def windowed_info(*options):
    """The boot's Info line of an accepted option the port does not act on, or None. The Data folder is missing, so
    the window's boot fails at once (the box printed, status 1): no window is opened."""
    # the windowed console leaves out the plain Info lines unless ZD_LOG asks for them (Gear/Logging, wave 8b-1)
    result = run(["--data", "/nonexistent/Data", *options], {"ZD_FATAL_BOX": "print", "ZD_LOG": "*=MSG"})
    assert result.returncode == 1, (result.returncode, result.stderr[-1000:])
    lines = [line[len(INFO_PREFIX):] for line in result.stderr.splitlines() if line.startswith(INFO_PREFIX)]
    assert len(lines) <= 1, lines
    return lines[0] if lines else None


def mapping_lines(contents):
    """The [AI]WAR9006 lines of a windowed boot whose install folder holds AIFunctionsMapping.txt with these lines (None:
    no file). The Data folder is missing again: the boot fails at once, after the check."""
    with tempfile.TemporaryDirectory(prefix="zd-install-") as install:
        if contents is not None:
            (Path(install) / "AIFunctionsMapping.txt").write_text(contents)
        result = run(["--data", str(Path(install) / "Data")], {"ZD_FATAL_BOX": "print"})
    assert result.returncode == 1, (result.returncode, result.stderr[-1000:])
    return [line for line in result.stderr.splitlines() if line.startswith("[AI]WAR9006")]


def main():
    assert japan() == 0, "the PC reports no territory: the Nursery keeps its charnel house"
    assert japan(["/Region:JP"]) == 1, "/Region:JP isn't the Japanese version"
    assert japan(["/Region:EU"]) == 0, "/Region:EU is the Japanese version"
    assert japan(env={"ZD_REGION": "JP"}) == 1, "ZD_REGION=JP isn't read as /Region:JP"
    assert japan(["/Region:EU"], {"ZD_REGION": "JP"}) == 0, "the command line does not win over the alias"
    print("ok  /Region: reaches the gamecode through the boot environment: /Region:JP and ZD_REGION=JP answer 1 to "
          "Test_IsJapanVersion, /Region:EU and none answer 0, the command line wins")

    assert ragdoll_cap() == 5
    assert ragdoll_cap(["/RagdollMaxCount:2"]) == 2
    assert ragdoll_cap(["/RagdollMaxCount"]) == 0
    assert ragdoll_cap(env={"ZD_EXE_FLAGS": "/RagdollMaxCount:4"}) == 4
    assert ragdoll_cap(["/RagdollMaxCount:2"], {"ZD_EXE_FLAGS": "/RagdollMaxCount:4"}) == 2
    print("ok  /RagdollMaxCount: 5 without it, 2 with /RagdollMaxCount:2, 0 bare, ZD_EXE_FLAGS=/RagdollMaxCount:4 gives 4 and "
          "the command line wins")

    assert windowed_info() is None
    assert windowed_info("/Region:JP", "/maxdtframes:30", "/RagdollMaxCount:2", "/nosound") is None
    assert windowed_info("/msaa:4", "/nouniverse", "/msaa") == "/msaa, /nouniverse"
    assert windowed_info("/Region:JP", "/fullscreen", "/res800x600", "/vsync") is None  # the display's start reads them
    assert windowed_info("/Region:JP", "/nocpp") == "/nocpp"
    assert mapping_lines(None) == []
    assert mapping_lines("' a comment\n40 ACT_CurFinished\n41 ACT_CurGet\n") == []
    assert mapping_lines("40 ACT_CurGet\n41 ACT_CurFinished\n") == [
        "[AI]WAR9006: AIFunctionsMapping.txt: ACT_CurFinished is index 41 in the file, 40 in the table",
        "[AI]WAR9006: AIFunctionsMapping.txt: ACT_CurGet is index 40 in the file, 41 in the table"]
    print("ok  the windowed boot checks AIFunctionsMapping.txt beside the Data folder: silent without it or when it agrees, "
          "one [AI]WAR9006 line a name whose index differs")

    headless = run(["--headless", DATA, "--wog", "M01M02_SafeHouseRoomSASS", "--input", "2 .", "/fullscreen"])
    assert headless.returncode == 0 and INFO_PREFIX not in headless.stderr, "the headless mode names the options"
    print("ok  the windowed boot names the accepted options it does not act on, once, and only when one was given "
          "(none for the ones it acts on, none in the headless mode)")


if __name__ == "__main__":
    main()
