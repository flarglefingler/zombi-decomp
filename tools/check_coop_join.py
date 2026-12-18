#!/usr/bin/env python3
"""Co-op step C4: joining a session from a save (docs/after-finishing/coop.md 5.3 and 12).

The host plays from a save (`--continue 0`, a Safe House save made by a bed as tools/check_saves.py makes it); a guest
joins with nothing but the host's address (`--coop-join`), each with its own save and config folders, over loopback.
 - the host's package is its save as it stands on disk: the guest gets exactly those bytes and puts them in its own
   slot 2, which the front end's two never are, so its own campaign is untouched (no slot 0 or 1 in its folder);
 - the guest continues the host's save (the same level state, "save: continued slot 2") and plays in the session: its
   pose reaches the host, which makes its body;
 - the player block of the profile is the guest's own: the first time a new survivor, picked at random among the unused
   ones (not the host's); the host's bed saves it, in a file of its own named by the host, and the next session with the same
   host takes it back (the same survivor, "from its last session").
Uses the installed game Data and temporary save/config folders; nothing enters the repo."""
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from check_saves import run as saves_run
from check_coop_spike import DATA, HEADLESS, ROOT, start, wait_for, finish, processes

BED = ["--teleport", "2.6,12.23,-12.30,55.5,0", "--teleport", "4.5,-83.3,-6.8,57.913,-90", "--bed-use",
       "WP_LD_Trigg_REST,5"]
FIRST_RUN = ["--wog", "M01M02_SafeHouseRoomSASS", "--start", "-77.5,11.156,57.922,0", "--profile", "rebirth", "--input",
             "90 .;2 E;64 .;20 . 0,26;30 .;40 E;420 .", "--give-item", "532,1,228", "--drc", *BED]


def session(temp, host_name, guest_name, host_extra, guest_extra, frames):
    """One host and one guest to the end of their scripts; the two texts."""
    for process in processes:
        if process.poll() is None:
            process.kill()
    processes.clear()
    host, host_out = start_in(Path(temp) / host_name, ["--input", f"{frames} .", "--every", "600", *host_extra,
                                                           "--coop-host", "0,Host"])
    port = int(wait_for(host_out, r"coop listening port=(\d+)", host, 120)[1])
    guest, guest_out = start_in(Path(temp) / guest_name, ["--every", "600", *guest_extra, "--coop-join",
                                                              f"127.0.0.1:{port},Guest"])
    try:
        finish(host, 300)
        finish(guest, 300)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
    assert host.returncode == 0 and guest.returncode == 0, f"exit {host.returncode}/{guest.returncode}\n" \
        f"{host_out.read_text(errors='replace')[-1500:]}\n{guest_out.read_text(errors='replace')[-1500:]}"
    return host_out.read_text(errors="replace"), guest_out.read_text(errors="replace")


def start_in(folder, extra):
    """start() of the spike's check, on a given folder (the save folders already hold what the run needs)."""
    folder.mkdir(exist_ok=True)
    log = (folder / "out.txt").open("w")
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_COOP_TRACE": "1",
           "ZD_LOG_FILE": str(folder / "log.txt")}
    process = subprocess.Popen([*HEADLESS, str(DATA), *extra, "--coop-pace"], cwd=ROOT, env=env, stdout=log,
                               stderr=subprocess.STDOUT, text=True)
    processes.append(process)
    return process, folder / "out.txt"


def leave_and_rejoin(temp):
    """A guest leaves while the host plays on; another joins: the first's body goes, the second's is made."""
    host_name, first_name, second_name = "leave-host", "leave-first", "leave-second"
    (temp / host_name).mkdir()
    saves_run(temp / host_name, *FIRST_RUN)
    for process in processes:
        if process.poll() is None:
            process.kill()
    processes.clear()
    host, host_out = start_in(temp / host_name, ["--continue", "0", "--input", "2400 .", "--every", "600", "--coop-host", "0,Host"])
    port = int(wait_for(host_out, r"coop listening port=(\d+)", host, 120)[1])
    first, first_out = start_in(temp / first_name, ["--every", "600", "--input", "240 .", "--coop-join", f"127.0.0.1:{port},First"])
    finish(first, 300)
    # the host sees it go (the connection's own timeout is a few seconds on the host's clock)
    wait_for(host_out, r"coop host body removed for player 1", host, 120)
    second, second_out = start_in(temp / second_name, ["--every", "600", "--input", "240 .", "--coop-join", f"127.0.0.1:{port},Second"])
    finish(second, 300)
    finish(host, 300)
    host_text = host_out.read_text(errors="replace")
    assert host_text.count("coop host body made for player 1") == 2, "the host did not make a body for each guest"
    assert "coop player left: First" in host_text and "coop player joined: Second" in host_text
    assert "coop package received" in second_out.read_text(errors="replace")
    print("ok    a guest leaves and another joins the host's running session: its body goes, the next one's is made")


def host_quits(temp):
    """The host ends first: the guest is told, goes back to the menu and is shown why on the co-op page (coop.md 12.29; it played
    on alone before)."""
    host_name, guest_name = "quit-host", "quit-guest"
    (temp / host_name).mkdir()
    saves_run(temp / host_name, *FIRST_RUN)
    host_text, guest_text = session(temp, host_name, guest_name, ["--continue", "0"], ["--input", "1500 ."], 200)
    assert re.search(r"coop (the host ended the session|the connection to the host was lost)", guest_text), \
        "the guest was not told the host ended"
    assert "coop guest back to the menu: the session is over" in guest_text, "the guest did not go back to the menu"
    assert 'coop menu message "The host closed the session."' in guest_text, "the guest's menu did not say why"
    print("ok    the host ends the session: the guest is told, goes back to the menu and is shown why")


def bodies_stand(text, who):
    """The remote body's bones (`coop body bones`, the head, the neck and the hands in metres from its feet) once its action plays: a survivor
    standing, as the retail third-person survivor does (the head about 1.6 m up, the hands at the sides, not up or out or past an arm's
    length). The mangled body of the first two-window run (no head, the chest folded, an arm up) had the hands at 2 to 4 m and the head at
    0.7 to 1.3 m: the aiming IK on a puppet with no aim, over an action that was not running."""
    playing = False
    armed = False
    shared = False  # (what its owner's third-person puppet plays, a wake-up lying in a bed, is not a standing body's pose: coop.md 12.19)
    seen = 0
    for line in text.splitlines():
        m = re.match(r"coop body third-person action=(-?\d+)", line)
        if m:
            shared = m[1] != "-1"
            continue
        if shared:
            continue
        m = re.search(r"coop body action=(-?\d+) kit=\S+ has=1 playing=(\d)", line)
        if m:
            playing = m[2] == "1"
            armed = False
            continue
        if line.startswith("coop body weapon "):  # (a body holding a weapon holds it at the chest: its hands are up and forward)
            armed = True
            continue
        m = re.search(r"coop body bones head=(\S+) neck=(\S+) right=(\S+) left=(\S+)", line)
        if not m or not playing:
            continue
        head, right, left = ([float(v) for v in m[i].split(",")] for i in (1, 3, 4))
        assert 1.45 < head[2] < 1.75, f"{who}: the body's head is {head[2]:.2f} m up: {line}"
        for hand in (right, left):
            reach = (hand[0] ** 2 + hand[1] ** 2) ** 0.5
            assert (0.7 < hand[2] < 1.6 and reach < 0.95 if armed else 0.5 < hand[2] < 1.3 and reach < 0.75), \
                f"{who}: a hand is out of place: {line}"
        seen += 1
    assert seen >= 3, f"{who}: the body's bones were read {seen} times with its action playing"


def host_checkpoint(temp):
    """Only the host uses the bed. The returning guest must keep its own survivor and inventory."""
    from check_saves import child, read_save, value
    host = temp / "checkpoint-host"
    host.mkdir()
    saves_run(host, *FIRST_RUN, "--drc-level", "2,120", "--give-item", "523,1,245",
              "--give-item", "511,1,255", "--give-item", "451,1,260")
    guest = temp / "checkpoint-guest"
    _, text = session(temp, host.name, guest.name, ["--continue", "0", *BED],
                      ["--input", "1000 .", "--inventory", "--drc", "--give-item", "101,13,228",
                       "--give-item", "452,1,230"], 1000)
    assert "1:6 -1/-1 2:1 6/13" in text, "missing starter bat or loaded pistol"
    assert all(item in text for item in (":520/2", ":511/1", ":523/1", ":532/1")), "missing party gear"
    assert ":451/1" not in text, "the guest inherited the host's personal upgrade kit"
    assert 'coop chat "Game saved." (system)' in text
    assert "coop guest checkpoint saved=1" in text
    who = re.search(r"coop guest survivor picked: (\d+)", text)[1]
    player = read_save(guest, next(guest.glob("ZombiU_coopplayer_*")).name, 0)
    items = child(child(child(player, "state"), "inventoryLayout"), "items").children
    assert any(value(item, "type") == 101 and value(item, "count") == 13 for item in items)
    _, text = session(temp, host.name, guest.name, ["--continue", "0"], ["--input", "480 .", "--inventory", "--drc"], 500)
    assert re.search(r"coop guest player survivor host=\d+ own=" + who + " new=0", text)
    assert "101 13/20" in text and ":452/1" in text
    assert ":451/1" not in text and ":523/1" in text
    print("ok    host save restored the guest's survivor and inventory")


def first_pickups(temp, guest_takes):
    """Keep the opening enabled. Direct starts mark the BOB movie as already seen."""
    base = ["--wog", "M01M02_SafeHouseRoomSASS", "--opening", "--drc", "--inventory",
            "--missions", "--cinematic-locks", "--every", "60", "--interact"]
    take = ["--teleport", "9,-77.06,6.9,57.92,90", "--input", "600 .;5 E;100 .;5 E;820 .",
            "--teleport", "13,-47.03,-7.8,57.91,0", "--loot-zombie", "15"]
    wait = ["--teleport", "9,-78.82,2.08,57.92,0", "--drc-level", "0,760"]
    kill = ["--zpaf", "0x100032,10000,6,6,14,.1,1"]
    who = "guest" if guest_takes else "host"
    host, guest = session(temp, who + "-takes-host", who + "-takes-guest",
                          base + (wait if guest_takes else take) + kill,
                          base + (take if guest_takes else wait + ["--input", "1470 ."]),
                          1600 if guest_takes else 1530)
    assert host.count("coop pickup taken id=DAD01CA1 type=521") == 1
    for trace in (host, guest):
        assert "0:520/2 18:532/1" in trace
        assert trace.count("coop bag granted locally: 3 items, pistol=1") == 1
        assert trace.count("coop bag cinematic started") == 1
        after = trace.split("coop bag cinematic started")[1]
        assert "cinematic locks inputs 0 third person 0" in after
        assert "mission 1 objective 7 completed" in trace
    print(f"ok    {who} takes the pad and bag, both survivors see the cinematic and regain control")


def bag_objective(temp):
    """After the BOB, even a late guest script reset cannot leave the marker active."""
    place = ["--wog", "M01M02_SafeHouseRoomSASS", "--missions", "--minimap"]
    host, guest = session(
        temp, "bag-host", "bag-guest",
        [*place, "--mission", "activate,1,7,0.5", "--give-item", "532,1,145"],
        [*place, "--mission", "reset,1,0,5", "--mission", "activate,1,7,5.1", "--input", "410 ."], 470)
    assert "mission 1 objective 7 completed" in host
    before, after = guest.split("mission 1 reset", 1)
    assert "mission 1 objective 7 completed" in before and "mission 1 objective 7 completed" in after
    assert "mission 1 objective 8 completed" in before
    marker = re.findall(r"minimap LD_MissionObjective_07\.obj (on|off) the objectives", guest)
    assert "on" in marker and marker[-1] == "off", f"stale BOB marker: {marker}"
    print("ok    the guest clears the BOB objective and marker and follows the host after a local reset")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-coop-join-") as temp:
        temp = Path(temp)
        host_folder = temp / "join-host"
        host_folder.mkdir()
        saves_run(host_folder, *FIRST_RUN)
        data = host_folder / "ZombiU_data_0"
        assert data.is_file(), "the host's save was not made"
        host_bytes = data.read_bytes()

        # the host plays from its save, the guest joins with nothing
        host_text, guest_text = session(temp, "join-host", "join-guest", ["--continue", "0", *BED],
                                        ["--input", "1450 .", *BED], 1450)
        sent = int(re.search(r"coop package sent: (\d+) bytes", host_text)[1])
        got = int(re.search(r"coop package received: (\d+) bytes", guest_text)[1])
        assert sent == got == len(host_bytes) - 16, f"package {sent}/{got} against the save's {len(host_bytes) - 16}"
        guest_folder = temp / "join-guest"
        assert (guest_folder / "ZombiU_data_2").read_bytes()[16:16 + 4] == host_bytes[16:16 + 4]
        assert not list(guest_folder.glob("ZombiU_data_[01]")), "the guest's own campaign slots were touched"
        print("ok    the host's save reaches the guest, which keeps it in slot 2 and leaves its own slots alone")
        assert "save: continued slot 2" in guest_text and "save: continued slot 0" in host_text
        assert "coop guest continues the host's save in slot 2" in guest_text
        picked = re.search(r"coop guest survivor picked: (\d+)", guest_text)
        m = re.search(r"coop guest player survivor host=(\d+) own=(\d+) new=1", guest_text)
        assert picked and m and m[1] != picked[1], "the guest has the host's survivor or none of its own:\n" + "\n".join(
            line for line in guest_text.splitlines() if ("coop" in line or "save" in line) and "zombie" not in line)[:1800]
        print("ok    the guest continues the host's campaign as a new survivor of its own, not the host's")
        assert re.search(r"coop host pose from=1 ", host_text), "the guest's pose never reached the host"
        print("ok    the guest plays in the session: its pose reaches the host")
        bodies_stand(host_text, "the host's body of the guest")
        bodies_stand(guest_text, "the guest's body of the host")
        print("ok    each body stands as a survivor does: the head 1.6 m up, the hands at its sides (the bones are read)")
        first_survivor = picked[1]

        # Both try the bed. Only the host sleeps, and the save checkpoints the guest.
        assert "bed use WP_LD_Trigg_REST: done" in host_text
        assert "bed use WP_LD_Trigg_REST: refused" in guest_text
        assert "save: slept at a bed" not in guest_text
        assert "coop body bed sleep" not in host_text
        sleep = guest_text.index("coop body bed sleep")
        wake = guest_text.index("coop body bed wake", sleep)
        assert "coop body third-person action=-1" in guest_text[wake:], "host never stood back up"
        assert "coop guest checkpoint saved=1" in guest_text
        assert list(guest_folder.glob("ZombiU_coopplayer_*")), "no guest checkpoint written"
        print("ok    only the host sleeps and the guest keeps a personal checkpoint")

        # the next session with the same host: the guest's own survivor again, and nothing new picked
        host_text, guest_text = session(temp, "join-host", "join-guest", ["--continue", "0"], ["--input", "300 ."], 300)
        assert re.search(r"coop guest player survivor host=\d+ own=%s new=0" % first_survivor, guest_text), \
            "the guest's player block was not the one of its last session (files: %s):\n" % sorted(
                p.name for p in guest_folder.glob("ZombiU_*")) + "\n".join(
                line for line in guest_text.splitlines() if ("coop" in line or "save" in line) and "zombie" not in line)[:1500]
        assert "coop guest survivor picked" not in guest_text
        print("ok    the next session with the same host gives the guest its own survivor back")

        host_checkpoint(temp)
        bag_objective(temp)
        first_pickups(temp, True)
        first_pickups(temp, False)
        leave_and_rejoin(temp)
        host_quits(temp)


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
