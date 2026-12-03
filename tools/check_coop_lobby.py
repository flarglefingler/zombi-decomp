#!/usr/bin/env python3
"""The co-op menu and lobby (docs/after-finishing/coop.md 12.25): two headless runs, paced in real time, go through the
real menus from the start screen, each with its own save and config folders, over loopback.
 - lobby_start: the host types a name (NAME), hosts a new game (CO-OP CAMPAIGN, HOST A GAME, NEW GAME); the guest types the
   host's address (JOIN A GAME) and is let in; both lobbies list "Alice" and "Player2"; the host's START loads M00 on both
   machines and the host makes the guest's body. Esc while typing the address goes back to the co-op page, not the top
   menu (a typed line keeps the keys from the game);
 - lobby_paste: the host's address pasted (Ctrl+V) into JOIN A GAME's line joins, a space and a line end pasted with it dropped;
 - lobby_refuse: a guest of another build (--coop-build-id) is refused, and told so on its message page;
 - lobby_close: the host leaves its lobby (Esc) with a guest in: the guest is told the host closed the session and is back
   on the co-op page;
 - lobby_log: CO-OP LOG turns the session's lines on in the log file and keeps the choice for the next run.
Uses the installed game Data and temporary save/config folders; nothing enters the repo."""
import os
import re
import socket
import subprocess
import sys
import tempfile
from pathlib import Path

from check_coop_spike import DATA, HEADLESS, ROOT, finish, processes, wait_for

NIGHTMARE = "ADD199BF"  # M00_Nightmare's level state, the new game's first

# From the start screen to the co-op page: the start screen's press, the top menu's CO-OP CAMPAIGN (the row under CAMPAIGN)
TO_COOP = "29 .;1 Enter;60 .;1 Down;20 .;1 Enter;90 ."


def typed(text):
    """The script's key presses that type `text` (US keys: digits, letters, '.', ':')"""
    steps = []
    for character in text:
        key = {".": "Period", ":": "LShift+Semicolon"}.get(character, character.upper())
        steps.append(f"1 {'LShift+' + key if character.isupper() else key};1 .")
    return ";".join(steps)


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def start(folder, script, frames, extra=(), trace=True, run="out"):
    folder.mkdir(exist_ok=True)
    log = (folder / f"{run}.txt").open("w")
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"),
           "ZD_LOG_FILE": str(folder / ("log.txt" if run == "out" else f"{run}-log.txt"))}
    if trace:
        env["ZD_COOP_TRACE"] = "1"
    else:
        env.pop("ZD_COOP_TRACE", None)
    process = subprocess.Popen([*HEADLESS, str(DATA), "--front-end-input", script, "--front-end-frames", str(frames),
                                "--coop-pace", *extra], cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT,
                               text=True)
    processes.append(process)
    return process, folder / f"{run}.txt"


def run_pair(temp, name, host_script, host_frames, guest_script, guest_frames, port, guest_extra=()):
    for process in processes:
        if process.poll() is None:
            process.kill()
    processes.clear()
    host, host_out = start(temp / f"{name}-host", host_script, host_frames, ["--coop-port", str(port)])
    wait_for(host_out, r"coop lobby hosting port=", host, 180)
    guest, guest_out = start(temp / f"{name}-guest", guest_script, guest_frames, guest_extra)
    try:
        finish(host, 400)
        finish(guest, 400)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
    return host_out.read_text(errors="replace"), guest_out.read_text(errors="replace")


def lists(text):
    """The rows of the menu lists the run showed (displaySoloMultiEvent's strings)"""
    return [line for line in text.splitlines() if "displaySoloMultiEvent" in line]


def levels(text):
    return re.findall(r"front end frame \d+ state 0x14 level ([0-9A-F]{8})", text)


def lobby_start(temp):
    port = free_port()
    # The host: NAME "Alice", HOST A GAME, NEW GAME, then START once the guest is in
    host_script = (f"{TO_COOP};1 Down;20 .;1 Down;20 .;1 Enter;30 .;{typed('Alice')};1 Enter;30 .;"
                   "1 Enter;30 .;1 Enter;1800 .;1 Enter;" + ";".join(["150 .;1 Enter"] * 12) + ";600 .")
    # The guest: JOIN A GAME, Esc (back to the co-op page), JOIN A GAME again, the address, Enter
    guest_script = (f"{TO_COOP};1 Down;20 .;1 Enter;30 .;{typed('12')};1 Esc;30 .;1 Down;20 .;1 Enter;30 .;"
                    f"{typed(f'127.0.0.1:{port}')};1 Enter;" + ";".join(["150 .;1 Enter"] * 24) + ";300 .")
    host_text, guest_text = run_pair(temp, "start", host_script, 4600, guest_script, 4300, port)

    assert 'coop lobby name set "Alice"' in host_text, "the host's name was not kept"
    assert re.search(r"coop lobby hosting port=%d" % port, host_text), "the host did not host"
    assert "coop lobby joined as player 1" in guest_text, "the guest did not join the host's lobby"
    # Esc while typing: the co-op page again (page 0), never the top menu (no CAMPAIGN list after the co-op page)
    pages = re.findall(r"coop menu page (\d)", guest_text)
    assert pages[:3] == ["3", "0", "3"], f"Esc while typing the address did not go back to the co-op page: {pages}"
    for who, text in (("host", host_text), ("guest", guest_text)):
        assert any("PLAYERS: Alice, Player2 |" in row for row in lists(text)), \
            f"the {who}'s lobby did not list Alice and Player2: {[r for r in lists(text) if 'PLAYERS' in r][-2:]}"
    assert re.search(r"coop lobby start new=1 easy=0 players=2", host_text), "the host's START did not count the guest"
    assert "coop lobby start received new=1" in guest_text, "the guest did not receive the START"
    for who, text in (("host", host_text), ("guest", guest_text)):
        assert NIGHTMARE in levels(text), f"the {who} did not load M00 after START: {levels(text)}"
    assert "coop host body made for player 1" in host_text, "the host made no body for the guest"
    print("ok    the menus host and join a lobby (names Alice and Player2), Esc while typing stays on the co-op page, "
          "START loads M00 on both and the host makes the guest's body")


def lobby_paste(temp):
    """A pasted address (Ctrl+V; Cmd+V in a window): JOIN A GAME's line takes the clipboard's text, the space and the line end
    pasted with it dropped, and the guest joins. Before, Ctrl+V typed a stray "v" into the line and the address did not resolve."""
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;30 .;1 Enter;900 ."
    guest_script = f"{TO_COOP};1 Down;20 .;1 Enter;30 .;1 LCtrl+V;5 .;1 Enter;600 ."
    host_text, guest_text = run_pair(temp, "paste", host_script, 1100, guest_script, 900, port,
                                     ["--coop-clipboard", f" 127.0.0.1:{port}\n"])
    assert "coop lobby joined as player 1" in guest_text, \
        f"the pasted address did not join: {re.findall(r'coop menu message \"([^\"]*)\"', guest_text)}"
    print("ok    JOIN A GAME takes a pasted address (Ctrl+V), the space and line end pasted with it dropped, and joins")


def lobby_refuse(temp):
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;30 .;1 Enter;900 ."
    guest_script = f"{TO_COOP};1 Down;20 .;1 Enter;30 .;{typed(f'127.0.0.1:{port}')};1 Enter;600 ."
    host_text, guest_text = run_pair(temp, "refuse", host_script, 1100, guest_script, 900, port,
                                     ["--coop-build-id", "7"])
    found = re.search(r'coop menu message "([^"]*)"', guest_text)
    assert found and "refused" in found[1] and "build" in found[1].lower(), \
        f"the guest of another build was not told it was refused: {found and found[1]}"
    assert "coop lobby joined" not in guest_text, "the guest of another build was let in"
    print(f"ok    a guest of another build is refused and told: \"{found[1]}\"")


def lobby_close(temp):
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;30 .;1 Enter;1500 .;1 Esc;300 ."
    guest_script = f"{TO_COOP};1 Down;20 .;1 Enter;30 .;{typed(f'127.0.0.1:{port}')};1 Enter;1800 ."
    host_text, guest_text = run_pair(temp, "close", host_script, 1900, guest_script, 2100, port)
    assert "coop lobby joined as player 1" in guest_text, "the guest did not join"
    found = re.search(r'coop menu message "([^"]*)"', guest_text)
    assert found and "closed" in found[1], f"the guest was not told the host closed the lobby: {found and found[1]}"
    print(f"ok    the host leaves its lobby: the guest is told \"{found[1]}\"")


def lobby_log(temp):
    """The co-op log (coop.md 12.29): with no trace switch set, CO-OP LOG (the co-op page's fourth row) turns the session's lines on
    in the game's log file and keeps the choice in the config folder; the next run has them from its start."""
    folder = temp / "log"
    script = f"{TO_COOP};1 Down;20 .;1 Down;20 .;1 Down;20 .;1 Enter;60 .;1 Esc;90 .;1 Enter;120 ."
    process, _ = start(folder, script, 700, trace=False, run="first")
    finish(process, 300)
    first = (folder / "first-log.txt").read_text(errors="replace")
    assert "coop log on" in first, "CO-OP LOG did not turn the log on"
    assert first.count("coop menu enter") == 1, \
        f"the co-op lines were not off before CO-OP LOG and on after it ({first.count('coop menu enter')} menu entries logged)"
    kept = (folder / "config" / "coop_log.txt")
    assert kept.is_file() and kept.read_text().strip() == "1", "the choice was not kept in the config folder"
    process, _ = start(folder, f"{TO_COOP};60 .", 300, trace=False, run="second")
    finish(process, 300)
    second = (folder / "second-log.txt").read_text(errors="replace")
    assert "coop menu enter" in second, "the next run did not log from its start"
    print("ok    CO-OP LOG turns the session's lines on in the log file, keeps the choice, and the next run logs from its start")


class _Keep:
    def __init__(self, folder):
        self.folder = folder

    def __enter__(self):
        Path(self.folder).mkdir(parents=True, exist_ok=True)
        return self.folder

    def __exit__(self, *args):
        return False


def main():
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    failed = 0
    # --keep DIR: the runs' folders kept there, for a look after a failure
    arguments = sys.argv[1:]
    keep = None
    if "--keep" in arguments:
        at = arguments.index("--keep")
        keep = arguments[at + 1]
        del arguments[at:at + 2]
    with (tempfile.TemporaryDirectory(prefix="zd-coop-lobby-") if not keep else _Keep(keep)) as temp:
        for name in arguments or ["lobby_start", "lobby_paste", "lobby_refuse", "lobby_close", "lobby_log"]:
            try:
                globals()[name](Path(temp))
            except AssertionError as error:
                failed += 1
                print(f"FAIL  {name}: {error}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
