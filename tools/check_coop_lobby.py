#!/usr/bin/env python3
"""The co-op menu and lobby (docs/after-finishing/coop.md 12.25): two headless runs, paced in real time, go through the
real menus from the start screen, each with its own save and config folders, over loopback.
 - lobby_start: the host types a name (NAME), hosts a new game (CO-OP CAMPAIGN, HOST A GAME, NEW GAME); the guest types the
   host's address (JOIN A GAME) and is let in; both lobbies list "Alice" and "Player2"; the host's START loads M00 on both
   machines and the host makes the guest's body. Esc while typing the address goes back to the co-op page, not the top
   menu (a typed line keeps the keys from the game);
 - lobby_continue: the host hosts its saved game (HOST A GAME, CONTINUE THE SAVED GAME, a Safe House bed's save made as
   tools/check_coop_join.py makes it); the guest joins and, at START, loads the host's resume level as the host does (the
   level is the save's player block's, which the guest replaces with its own: coop.md 12.70);
 - lobby_paste: the host's address pasted (Ctrl+V) into JOIN A GAME's line joins, a space and a line end pasted with it dropped;
 - lobby_lan: the guest finds the host's lobby on the local network (FIND GAMES ON THIS NETWORK, Bonjour) and joins it;
 - lobby_refuse: a guest of another build (--coop-build-id) is refused, and told so on its message page;
 - lobby_close: the host leaves its lobby (Esc) with a guest in: the guest is told the host closed the session and is back
   on the co-op page;
 - lobby_log: DEBUG LOG turns the session's lines on in the log file and keeps the choice for the next run.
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
# From the co-op page to the typed address: JOIN A GAME, then its first choice, JOIN BY ADDRESS (coop.md 12.30)
TO_NAME = "1 Down;20 .;1 Down;20 .;1 Enter;60 .;" + "1 Down;20 .;" * 3 + "1 Enter;30 ."
TO_ADDRESS = "1 Down;20 .;1 Enter;60 .;1 Enter;30 ."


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


def lobby_back(temp):
    """Name and address cancellation and both parent pages use the unselected Back animation."""
    back = "1 Esc;60 .;1 Esc;60 ."
    script = f"{TO_COOP};{TO_NAME};{back};{TO_ADDRESS};{back}"
    process, out = start(temp / "back", script, 900)
    finish(process, 180)
    text = out.read_text(errors="replace").split("coop menu enter", 1)[-1]
    assert re.findall(r"coop menu page (\d+)", text) == ["8", "2", "8", "0", "6", "3", "6", "0"]
    assert sum("sent |1 |0 |1 |" in row for row in lists(text)) == 4
    print("ok    Back animates on name, settings, address and join menus")


def lobby_start(temp):
    port = free_port()
    # The host: NAME "Alice", HOST A GAME, NEW GAME, then START once the guest is in
    host_script = (f"{TO_COOP};{TO_NAME};{typed('Alice')};1 Enter;30 .;1 Esc;60 .;"
                   "1 Enter;60 .;1 Enter;1800 .;1 Enter;" + ";".join(["150 .;1 Enter"] * 12) + ";600 .")
    # The guest: JOIN A GAME, Esc (back to the co-op page), JOIN A GAME again, the address, Enter
    guest_script = (f"{TO_COOP};{TO_ADDRESS};{typed('12')};1 Esc;60 .;1 Enter;30 .;"
                    f"{typed(f'127.0.0.1:{port}')};1 Enter;" + ";".join(["150 .;1 Enter"] * 24) + ";300 .")
    host_text, guest_text = run_pair(temp, "start", host_script, 4600, guest_script, 4300, port)

    assert 'coop lobby name set "Alice"' in host_text, "the host's name was not kept"
    assert re.search(r"coop lobby hosting port=%d" % port, host_text), "the host did not host"
    assert "coop lobby joined as player 1" in guest_text, "the guest did not join the host's lobby"
    # Esc while typing: JOIN A GAME's choice again (page 6), never the top menu (no CAMPAIGN list after the co-op page)
    pages = re.findall(r"coop menu page (\d)", guest_text)
    assert pages[:4] == ["6", "3", "6", "3"], f"Esc while typing the address did not go back to the join choice: {pages}"
    for who, text in (("host", host_text), ("guest", guest_text)):
        assert any("PLAYERS: Alice, Player2 |" in row for row in lists(text)), \
            f"the {who}'s lobby did not list Alice and Player2: {[r for r in lists(text) if 'PLAYERS' in r][-2:]}"
    assert re.search(r"coop lobby start new=1 easy=0 players=2", host_text), "the host's START did not count the guest"
    assert "coop lobby start received new=1" in guest_text, "the guest did not receive the START"
    for who, text in (("host", host_text), ("guest", guest_text)):
        assert NIGHTMARE in levels(text), f"the {who} did not load M00 after START: {levels(text)}"
    assert "coop host body made for player 1" in host_text, "the host made no body for the guest"
    print("ok    the menus host and join a lobby (names Alice and Player2), Esc while typing goes back to the join choice, "
          "START loads M00 on both and the host makes the guest's body")


def lobby_rejoin(temp):
    """Kill the guest in play and reconnect from a fresh process before the old peer times out."""
    from check_coop_join import FIRST_RUN
    from check_saves import run as saves_run
    port = free_port()
    host_dir, guest_dir = temp / "rejoin-host", temp / "rejoin-guest"
    host_dir.mkdir(exist_ok=True)
    saves_run(host_dir, *FIRST_RUN, "--drc-level", "2,120")
    script = f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;4500 ."
    host, out = start(host_dir, f"{TO_COOP};1 Enter;60 .;1 Enter;1200 .;1 Enter;7200 .",
                      8700, ["--coop-port", str(port)])
    try:
        wait_for(out, "coop lobby hosting port=", host, 120)
        first, _ = start(guest_dir, script, 4900)
        wait_for(host_dir / "log.txt", "coop host body made for player 1", host, 120)
        first.kill()
        finish(first, 10)
        second, _ = start(guest_dir, script, 4900, run="second")
        log = guest_dir / "second-log.txt"
        wait_for(log, "coop joined at host serial=", second, 90)
        wait_for(log, "coop minimap shown=1 on=1 naked=0 pad=1 level=2 cinematic=0", second, 90)
        text = log.read_text(errors="replace")
        assert "coop lobby joined as player 1" in text, "the guest left a second player behind"
        assert "coop lobby start received new=0" in text
        assert "coop guest player survivor" in text
        print("ok    restarted guest reused its slot and spawned at the live host")
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
                process.wait()
        processes.clear()


def lobby_cheats(temp):
    """A hosted campaign can use Tab to give a weapon. Leaving and hosting again resets permission."""
    down = "1 Down;20 .;"
    host = "1 Enter;60 .;1 Enter;90 .;"
    toggle = down * 4 + "1 Enter;60 .;" + down * 3 + "1 Enter;35 .;1 Esc;90 .;"
    give = f"1 grave;2 .;{typed('give')};1 Space;2 .;{typed('um')};1 Tab;2 .;1 Enter;2 .;1 grave;30 ."
    for name, setup in (("on", toggle), ("reset", toggle + "1 Esc;90 .;" + host)):
        script = TO_COOP + ";" + host + setup + "1 Enter;" + "130 .;1 Enter;" * 11 + "300 .;" + give
        folder = (temp / f"cheats-{name}").resolve()
        folder.mkdir(exist_ok=True)
        env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"),
               "ZD_COOP_TRACE": "1", "ZD_CONSOLE": "0"}
        frames = sum(int(step.split()[0]) for step in script.split(";"))
        out = subprocess.check_output([*HEADLESS, str(DATA), "--front-end-input", script,
                                       "--front-end-frames", str(frames), "--coop-port", str(free_port())],
                                      cwd=ROOT, env=env, stderr=subprocess.STDOUT, text=True, timeout=180)
        assert "coop lobby start new=1" in out
        assert out.count("coop lobby hosting port=") == (2 if name == "reset" else 1)
        assert ("console weapon WPN_UMP45_Entity: given" in out) == (name == "on")
        if name == "reset":
            assert "console >" not in out
    print("ok  host weapon completion and lobby cheat reset")


def lobby_appearance(temp):
    port = free_port()
    down = "1 Down;20 .;"
    choose = f"{down}1 Enter;30 .;{down * 6}1 Enter;30 .;{down}1 Enter;30 .;1 Esc;60 .;"
    # Choose independently, then check the guest’s Settings while the host starts.
    advance = "150 .;1 Enter;" * 14 + "500 ."
    host = (f"{TO_COOP};1 Enter;60 .;1 Enter;70 .;{down * 3}1 Enter;30 .;1 Right;30 .;"
            f"{choose}1500 .;1 Enter;{advance}")
    guest = (f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;180 .;{down * 2}1 Enter;30 .;"
             f"{choose}{down * 3}1 Enter;30 .;1 Down;30 .;1 Enter;30 .;1 Esc;60 .;{advance}")
    h, g = run_pair(temp, "appearance", host, 4700, guest, 4400, port)
    for log, sex in ((h, "Female"), (g, "Male")):
        assert "|APPEARANCE |SETTINGS |LEAVE" in log
        assert f"GENDER: {sex} |Profession: " in log and "Character: " not in log
        assert "|PREVIOUS" in log and "coop menu page 10" in log
        selected = re.search(r"coop appearance selected entry=(\d+) model=(\d+) job=(\d+)", log)
        assert selected and f"coop appearance settled entry={selected[1]} job={selected[3]}" in log
        assert NIGHTMARE in levels(log)
    assert "DISPLAY NAMETAGS: ON" in g and "DISPLAY NAMETAGS: OFF" in g
    assert (temp / "appearance-guest/config/coop_nametags.txt").read_text().strip() == "0"
    print("ok    fresh lobby survivors and local nametag preference")


def lobby_continue(temp):
    from check_coop_join import FIRST_RUN
    from check_saves import run as saves_run
    port = free_port()
    saves_run(temp / "continue-host", *FIRST_RUN)
    assert (temp / "continue-host" / "ZombiU_data_0").is_file(), "the host's save was not made"
    # The host: HOST A GAME, CONTINUE THE SAVED GAME, START once the guest is in; the guest joins by address
    host_script = f"{TO_COOP};1 Enter;60 .;1 Enter;1500 .;1 Enter;2400 ."
    guest_script = f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;3400 ."
    host_text, guest_text = run_pair(temp, "continue", host_script, 4000, guest_script, 3700, port)

    for log in (host_text, guest_text):
        assert "|SETTINGS |LEAVE" in log and "|APPEARANCE" not in log
    assert "coop lobby start new=0" in host_text, "the host did not start its saved game"
    assert "coop lobby start received new=0" in guest_text, "the guest did not receive the START"
    host_levels, guest_levels = levels(host_text), levels(guest_text)
    assert host_levels and host_levels[0] != NIGHTMARE, f"the host did not continue its save: {host_levels}"
    assert guest_levels[:1] == host_levels[:1], f"the guest did not load the host's level: {guest_levels} against {host_levels}"
    assert "coop host body made for player 1" in host_text, "the host made no body for the guest"
    print(f"ok    a saved game hosted from the menu: the guest loads the host's resume level ({host_levels[0]}) and is in")


def lobby_paste(temp):
    """A pasted address (Ctrl+V; Cmd+V in a window): JOIN A GAME's line takes the clipboard's text, the space and the line end
    pasted with it dropped, and the guest joins. Before, Ctrl+V typed a stray "v" into the line and the address did not resolve."""
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;60 .;1 Enter;900 ."
    guest_script = f"{TO_COOP};{TO_ADDRESS};1 LCtrl+V;5 .;1 Enter;600 ."
    host_text, guest_text = run_pair(temp, "paste", host_script, 1100, guest_script, 900, port,
                                     ["--coop-clipboard", f" 127.0.0.1:{port}\n"])
    assert "coop lobby joined as player 1" in guest_text, \
        f"the pasted address did not join: {re.findall(r'coop menu message \"([^\"]*)\"', guest_text)}"
    print("ok    JOIN A GAME takes a pasted address (Ctrl+V), the space and line end pasted with it dropped, and joins")


def lobby_chat(temp):
    """Enter and Esc belong to the draft even when START is highlighted."""
    port = free_port()
    host = (f"{TO_COOP};1 Enter;60 .;1 Enter;950 .;1 Y;2 .;{typed('ready')};1 Enter;450 .")
    guest = (f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;180 .;"
             f"1 Y;2 .;{typed('cancel')};1 Esc;30 .;1 Y;2 .;{typed('hello')};1 Enter;820 .")
    h, g = run_pair(temp, "chat", host, 1770, guest, 1500, port)
    for log in (h, g):
        assert log.count('coop chat "Player1: ready"') == 1
        assert log.count('coop chat "Player2: hello"') == 1
        assert "Player2: cancel" not in log
        assert "coop lobby start" not in log and "coop lobby left" not in log.split('coop chat "Player1: ready"')[0]
    print("ok    both players can chat and cancel drafts before START")


def lobby_privacy(temp):
    port = free_port()
    down = "1 Down;20 .;"
    private = f"{TO_COOP};{down * 2}1 Enter;60 .;{down * 2}1 Enter;30 .;1 Esc;60 ."
    host = f"{private};1 Enter;60 .;1 Enter;90 .;1 Down;30 .;1 Enter;1350 ."
    guest = f"{private};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;180 .;1 Enter;600 ."
    h, g = run_pair(temp, "privacy", host, 2050, guest, 1530, port)
    assert "COPY LAN ADDRESS |" in h and "coop lobby joined as player 1" in g
    for log in (h, g):
        assert "HIDE IP ADDRESS: ON" in log
        assert "coop lobby address [hidden]" in log
        assert not any("127.0." in row or f":{port}" in row for row in lists(log))
    print("ok    hidden addresses can still be entered, joined and selected for copying")


def lobby_lan(temp):
    """The local network (coop.md 12.30): a hosted lobby announces itself (Bonjour); the guest's JOIN A GAME, FIND GAMES ON THIS
    NETWORK lists it ("Lan<port>'s game - 1/4 PLAYERS") without any address typed, and Enter on it joins."""
    port = free_port()
    name = f"Lan{port}"
    # the host: NAME (a name of its own, so its record is told from any other on the network), HOST A GAME, NEW GAME
    host_script = (f"{TO_COOP};{TO_NAME};{typed(name)};1 Enter;30 .;1 Esc;60 .;"
                   "1 Enter;60 .;1 Enter;1500 .")
    # the guest: JOIN A GAME, FIND GAMES ON THIS NETWORK, a few seconds' search, Enter on the first game
    guest_script = f"{TO_COOP};1 Down;20 .;1 Enter;60 .;1 Down;20 .;1 Enter;300 .;1 Enter;600 ."
    host_text, guest_text = run_pair(temp, "lan", host_script, 1800, guest_script, 1300, port)
    assert re.search(r'coop lan announced "%s\'s game" port=%d' % (name, port), host_text), "the host's lobby was not announced"
    found = re.search(r'coop lan found "%s\'s game" at (\S+) players=1 same_build=1' % name, guest_text)
    assert found, f"the guest's search did not find the host's game: {re.findall(r'coop lan .*', guest_text)[:5]}"
    assert any(f"{name}'s game - 1/4 PLAYERS" in row for row in lists(guest_text)), "the list did not show the host's game"
    assert re.search(r'coop menu lan join "%s\'s game"' % name, guest_text), "Enter on the found game did not join it"
    assert "coop lobby joined as player 1" in guest_text, "the guest did not get into the host's lobby"
    assert re.search(r"coop lan (withdrawn|announced .* players=2)", host_text), "the host's record did not follow its lobby"
    print(f"ok    FIND GAMES ON THIS NETWORK lists the host's lobby ({name}'s game at {found[1]}) and Enter on it joins")


def lobby_refuse(temp):
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;60 .;1 Enter;900 ."
    guest_script = f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;600 ."
    host_text, guest_text = run_pair(temp, "refuse", host_script, 1100, guest_script, 900, port,
                                     ["--coop-build-id", "7"])
    found = re.search(r'coop menu message "([^"]*)"', guest_text)
    assert found and "refused" in found[1] and "build" in found[1].lower(), \
        f"the guest of another build was not told it was refused: {found and found[1]}"
    assert "coop lobby joined" not in guest_text, "the guest of another build was let in"
    print(f"ok    a guest of another build is refused and told: \"{found[1]}\"")


def lobby_close(temp):
    port = free_port()
    host_script = f"{TO_COOP};1 Enter;60 .;1 Enter;1500 .;1 Esc;300 ."
    guest_script = f"{TO_COOP};{TO_ADDRESS};{typed(f'127.0.0.1:{port}')};1 Enter;1800 ."
    host_text, guest_text = run_pair(temp, "close", host_script, 1900, guest_script, 2100, port)
    assert "coop lobby joined as player 1" in guest_text, "the guest did not join"
    found = re.search(r'coop menu message "([^"]*)"', guest_text)
    assert found and "closed" in found[1], f"the guest was not told the host closed the lobby: {found and found[1]}"
    print(f"ok    the host leaves its lobby: the guest is told \"{found[1]}\"")


def lobby_log(temp):
    """The co-op log (coop.md 12.29): with no trace switch set, DEBUG LOG in SETTINGS turns the session's lines on
    in the game's log file and keeps the choice in the config folder; the next run has them from its start."""
    folder = temp / "log"
    script = f"{TO_COOP};1 Down;20 .;1 Down;20 .;1 Enter;60 .;1 Enter;60 .;1 Esc;60 .;1 Esc;90 .;1 Enter;120 ."
    process, _ = start(folder, script, 700, trace=False, run="first")
    finish(process, 300)
    first = (folder / "first-log.txt").read_text(errors="replace")
    assert "coop log on" in first, "DEBUG LOG did not turn the log on"
    assert first.count("coop menu enter") == 1, \
        f"the co-op lines were not off before DEBUG LOG and on after it ({first.count('coop menu enter')} menu entries logged)"
    kept = (folder / "config" / "coop_log.txt")
    assert kept.is_file() and kept.read_text().strip() == "1", "the choice was not kept in the config folder"
    process, _ = start(folder, f"{TO_COOP};60 .", 300, trace=False, run="second")
    finish(process, 300)
    second = (folder / "second-log.txt").read_text(errors="replace")
    for text in (first, second):
        assert not any(line in text for line in ("coop shown zombie", "coop body arms", "coop guest batch"))
    assert "coop menu enter" in second, "the next run did not log from its start"
    print("ok    DEBUG LOG turns the session's lines on in the log file, keeps the choice, and the next run logs from its start")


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
        for name in arguments or ["lobby_back", "lobby_start", "lobby_cheats", "lobby_appearance", "lobby_continue", "lobby_rejoin", "lobby_paste", "lobby_chat", "lobby_privacy", "lobby_lan", "lobby_refuse", "lobby_close", "lobby_log"]:
            try:
                globals()[name](Path(temp))
            except AssertionError as error:
                failed += 1
                print(f"FAIL  {name}: {error}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
