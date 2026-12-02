#!/usr/bin/env python3
"""Co-op step C5: the host's world on the guest (docs/after-finishing/coop.md 12). It grows with the step's parts; now:

The guest pushes the Safe House subway's roaming zombie (the shove of `zombie_shove`): the paf the guest's player sends is
not applied on the guest (its zombies are the host's puppets) but goes to the host, which delivers it to its own zombie as
a hit of the guest's body; the zombie's reaction (its action) is the host's, and the guest shows it through the zombie
states. A host and a guest in the same place, each with its own save and config folders, over loopback.
Uses the installed game Data and temporary save/config folders; nothing enters the repo."""
import os
import re
import sys
import tempfile
from pathlib import Path

from check_coop_join import start_in, session
from check_coop_spike import DATA, finish, processes, wait_for

WOG = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
SHOVE_START = ["--start", "3.99,3.3,55.5,270", "--local-second", "4"]
# (the host stands a metre aside: its body on the guest is a body the guest's own would be pushed by)
HOST_SHOVE_START = ["--start", "5.4,3.3,55.5,270", "--local-second", "4"]


DOOR_LINE = re.compile(r"^\s*(\d+)\s+\S+ door (?:listed|moves|state) GPE_Door_WoodCardLocker\(\$DAD\)\.obj .*sight ([+-]?[\d.]+),([+-]?[\d.]+)",
                       re.M)


def door_world(temp):
    """The host opens a card door (it has the card, `check_door_attachments.py`'s door); the guest stands still: the door's
    places on the host reach the guest's object, which shows the host's open door although its own door never opened."""
    place = ["--wog", "M01M02_SafeHouseRoomSASS", "--start", "-36.5,-15.535,60.941,0"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--give-item", "523,1", "--every", "20", "--doors",
                                                             "--input", "30 .;2 E;300 ."],
                                    [*place, "--every", "20", "--doors", "--input", "332 ."], 332)
    host = [(int(m[1]), float(m[2]), float(m[3])) for m in DOOR_LINE.finditer(host_text)]
    guest = [(int(m[1]), float(m[2]), float(m[3])) for m in DOOR_LINE.finditer(guest_text)]
    assert host and guest, "the door was not listed"

    def angle(sight):
        import math
        return math.degrees(math.atan2(sight[1], sight[0]))

    opened = angle(host[-1][1:]) - angle(host[0][1:])
    assert abs(opened) > 60.0, f"the door never opened on the host: {opened:.1f} degrees"
    shown = angle(guest[-1][1:]) - angle(host[0][1:])  # (the door starts shut on both: its first line may be after its start)
    assert abs(shown - opened) < 3.0, (f"the guest's door ended at {shown:.1f} degrees, the host's at {opened:.1f}: guest "
                                        f"{[(g[0], round(angle(g[1:]), 1)) for g in guest[-8:]]}, host "
                                        f"{[(h[0], round(angle(h[1:]), 1)) for h in host[-4:]]}")
    assert len({round(g[1], 2) for g in guest}) > 6, "the guest's door did not swing: it jumped"
    print("ok    a door the host opens swings open on the guest too (the level objects' places)")


def door_use(temp):
    """The guest uses a door (E at the Palace's plain metal door): its use goes to the host, which opens the door as the guest's
    body used it; the door swings open on the host and on the guest, whose own gamecode never opens it."""
    place = ["--wog", "M06_PalacetoPalaceSAS1", "--start", "-301.137,51.2,6.0,90", "--every", "20", "--doors"]
    # (the host stands a step behind: two bodies that start in one place push each other apart)
    behind = ["--wog", "M06_PalacetoPalaceSAS1", "--start", "-301.137,49.4,6.0,90", "--every", "20", "--doors"]
    host_text, guest_text = session(temp, "host", "guest", [*behind, "--input", "340 ."],
                                    [*place, "--input", "60 .;2 E;278 ."], 340)
    assert re.search(r"coop guest use sent key=\w+ tag=0", guest_text), "the guest's use of the door was not sent"
    assert re.search(r"coop host use from=1 key=\w+ tag=0 used=1", host_text), "the host did not use the door for the guest"
    line = re.compile(r"^\s*(\d+)\s+\S+ door (?:listed|moves|state) GPE_Door_MetalPalace\.obj .*sight ([+-]?[\d.]+),([+-]?[\d.]+)", re.M)

    def swing(text):
        import math
        rows = [math.degrees(math.atan2(float(m[3]), float(m[2]))) for m in line.finditer(text)]
        return rows

    host, guest = swing(host_text), swing(guest_text)
    assert host and max(abs(a - 90.0) for a in host) > 60.0, f"the door did not open on the host: {host[:3]} .. {host[-3:]}"
    assert max(abs(a - 90.0) for a in guest) > 60.0 and len({round(g, 1) for g in guest}) > 6, \
        f"the door did not swing open on the guest: {guest[:3]} .. {guest[-3:]}"
    print("ok    a guest's use of a door goes to the host, which opens it: the door swings open on both")


def exec_replay(temp):
    """The level's scripts run on the host; each exec it runs is named to the guest (a trigger's id: its method, object, classes and
    parameters' bytes, the same on both), which runs its own copy of that trigger as a replay. A guest's own execs do not run."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--input", "300 ."], [*place, "--input", "300 ."], 300)
    sent = len(re.findall(r"coop host exec id=", host_text))
    found = len(re.findall(r"coop guest exec id=\w+ found=1", guest_text))
    missing = len(re.findall(r"coop guest exec id=\w+ found=0", guest_text))
    assert sent > 100, f"the host ran few execs: {sent}"
    # (the last one may leave the host as the guest's script ends)
    assert missing == 0 and sent - 2 <= found <= sent, f"the guest found {found} of the host's {sent} execs ({missing} unknown)"
    print("ok    the scripts' execs the host runs are replayed on the guest, each on its own copy of the trigger")


def zombie_target(temp):
    """The host's rules over every player: an omniscient zombie 22 m from the host's own player and 9 m from the guest's body goes
    for the nearer one (the DLL takes the first slot detected, the host's: ours takes the nearest in a session)."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00",
                                     "--omniscient", "Roaming_00", "--every", "40", "--input", "400 ."],
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", "400 ."], 400)
    pose = re.findall(r"coop host pose from=1 seq=\d+ sent=\d+ at=\d+ x=(\S+) y=(\S+) z=(\S+)", host_text)
    assert pose, "the guest's pose never reached the host"
    guest = (float(pose[-1][0]), float(pose[-1][1]))
    at = [tuple(float(v) for v in m.split(",")[:2]) for m in re.findall(
        r"zombie LD_Spawner_Scripted_Roaming_00\.obj st \d+ at ([-\d.,]+) sight", host_text)]
    assert len(at) > 5, "no row of the roaming zombie"
    import math
    first, last = math.dist(at[0], guest), math.dist(at[-1], guest)
    assert last < first - 4.0 and last < 4.0, f"the zombie did not go for the guest's body: {first:.1f} m then {last:.1f} m"
    print("ok    a zombie near the guest's body and far from the host's player goes for the guest")


def zombie_hurts(temp):
    """The same zombie reaches the guest's body and punches it: the punch's paf (the zombie's hit on the body's puppet, which the host
    hears for it) goes to the guest, whose own player takes it as it takes a zombie's punch in a single-player game. (A grab goes the
    same way: the zombie's side of it on the host, the bite sent to the guest.)"""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00",
                                     "--omniscient", "Roaming_00", "--every", "40", "--input", "1500 ."],
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", "1500 ."], 1500)
    sent = re.findall(r"coop host damage sent to=1 zombie=(\w+) type=(\S+) damage=(\S+)", host_text)
    assert sent, "the zombie never hurt the guest's body:\n" + host_text[-600:]
    taken = re.findall(r"coop guest damage from zombie=(\w+) type=(\S+) damage=(\S+) delivered=(\d)", guest_text)
    assert len(taken) == len(sent) and all(t[3] == "1" for t in taken), f"the guest took {taken} of the host's {sent}"
    assert [t[:3] for t in taken] == [s[:3] for s in sent], "the guest took other pafs than the host sent"
    print("ok    a zombie's punch on the guest's body goes to the guest, which takes it on its own player")


def area_follow(temp):
    """The host changes level (an airlock's load, `--area-change`): the guest is told, makes the same level change, and both make the
    other's body again in the new level (the old level's bodies went with it) and go on sending poses."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--area-change", "M02_SupermarketSAS1toSupermarketEXT,300,6"],
                                    [*place, "--input", "3000 ."], 3000)
    assert re.search(r"coop host area serial=1 state=\w+ map=300", host_text), "the host's level change was not named to the guest"
    assert re.search(r"coop guest area followed serial=1 state=\w+ map=300", guest_text), "the guest did not follow the level change"
    assert guest_text.count("zombies' kit managers (M02_SupermarketSAS1toSupermarketEXT.wog)") == 1, "the guest did not load the host's level"
    assert host_text.count("coop host body made for player 1") == 2, "the host did not make the guest's body again in the new level"
    assert guest_text.count("coop guest body made for slot 1") == 2, "the guest did not make the host's body again in the new level"
    last = re.findall(r"coop host pose from=1 seq=\d+ sent=\d+ at=\d+ x=(\S+) y=(\S+) z=\S+", host_text)[-1]
    assert float(last[0]) < -50.0, f"the guest's poses never came from the new level: {last}"
    print("ok    a level change of the host is followed by the guest: the same level, and the bodies made again in it")


def guest_rebirth(temp):
    """The guest dies of the zombie's punches on its own machine and goes on through its own rebirth (a new survivor, a level load); the
    session goes on: the guest makes the host's body again in its new level and the host gets its poses from there."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00",
                                     "--omniscient", "Roaming_00", "--every", "40", "--input", "4000 ."],
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", "2400 .;2 Enter;1500 ."], 4000)
    assert "REBIRTH_Cine.wor" in guest_text, "the guest did not die and be reborn"
    assert guest_text.count("coop guest body made for slot 1") >= 2, "the guest did not make the host's body again after its rebirth"
    poses = re.findall(r"coop host pose from=1 seq=\d+ sent=\d+ at=\d+ x=(\S+) y=(\S+) z=\S+", host_text)
    assert len(poses) > 600 and abs(float(poses[-1][0]) - 7.0) > 20.0, f"the host got no poses from the guest's new life: {poses[-1:]}"
    print("ok    a guest killed by the host's zombies is reborn on its own machine and the session goes on")


def gaps(texts, pattern):
    times = [int(m) for m in re.findall(pattern, texts)]
    assert len(times) > 100, f"too few messages for {pattern}: {len(times)}"
    return max(b - a for a, b in zip(times, times[1:]))


def zombie_sync(temp):
    """A guest has the zombies the host has and no others: its own spawners do not spawn, a zombie the host names that it has none of is made,
    one the host stopped naming is removed. At the end both have the same number of spawners' zombies and the guest follows every one."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "7,-7,55.5,-90"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--input", "900 ."], [*place, "--input", "900 ."], 900)
    host = re.findall(r"coop host census alive=\d+ spawners=(\d+) following=0", host_text)
    guest = re.findall(r"coop guest census alive=\d+ spawners=(\d+) following=(\d+)", guest_text)
    assert host and guest, "no census lines"
    assert guest[-1][0] == host[-1] and guest[-1][1] == host[-1], f"the guest has {guest[-1]} zombies, the host {host[-1]}"
    print("ok    a guest's zombies are the host's: the same number, each following one of the host's")

    # ... and each wears the look the host's spawner made it with (the model, the gender, the picks)
    def looks(text, who):
        rows = re.findall(rf"coop {who} zombie look key=(\w+) known=1 family=(\S+) manager=(\S+) outfit=(\S+) shape=(\S+) head=(\S+) skin=(\S+) body=(\S+) acc=(\S+) hat=(\S+)", text)
        return {r[0]: r[1:] for r in rows}  # (the last census's)

    host_looks, guest_looks = looks(host_text, "host"), looks(guest_text, "guest")
    shared = set(host_looks) & set(guest_looks)
    assert len(shared) >= 5, f"few zombies to compare: {len(shared)}"
    differ = [k for k in shared if host_looks[k] != guest_looks[k]]
    assert not differ, f"the guest's zombies {differ[:3]} do not look as the host's: {[(host_looks[k], guest_looks[k]) for k in differ[:2]]}"
    print(f"ok    each of the guest's {len(shared)} zombies wears the host's look (family, outfit, shape, head, skin, body materials, accessory, hat)")


def pause_and_focus(temp):
    """In a session the host's pause menu leaves the world running (its zombies go on, the guest keeps getting them, its link goes on) and
    locks its player's input; a guest's window's focus loss pauses nothing: the host keeps its poses."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00",
                                     "--omniscient", "Roaming_00", "--every", "20", "--input", "200 .;1 Esc;400 W"],
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", "200 .;300 unfocused;200 ."], 701)
    assert "coop pause opened: the world keeps running" in host_text, "the host's pause did not open"
    assert "coop pause opened" not in guest_text, "the guest's focus loss paused"
    rows = [(int(m[1]), float(m[2]), float(m[3])) for m in re.finditer(
        r"^\s*(\d+)\s+\S+ zombie LD_Spawner_Scripted_Roaming_00\.obj st \d+ at ([-\d.]+),([-\d.]+)", host_text, re.M)]
    paused = [r for r in rows if r[0] > 210]
    import math
    assert len(paused) > 10 and math.dist(paused[0][1:], paused[-1][1:]) > 3.0, "the host's zombie stood still under the host's pause"
    feet = [(float(m[2]), float(m[3])) for m in re.finditer(
        r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+[-\d.]+\s", host_text, re.M) if int(m[1]) > 210]
    assert len(feet) > 5 and max(math.dist(f, (-12.2, -14.278)) for f in feet) < 1.0, \
        "the host's player moved under its pause menu (its input is locked)"
    assert gaps(guest_text, r"coop guest batch host=(\d+)") < 400, "the host's zombie states stopped under a pause"
    assert gaps(host_text, r"coop host pose from=1 seq=\d+ sent=\d+ at=(\d+)") < 400, "the guest's poses stopped under its pause"
    print("ok    a pause (the host's, the guest's) and a focus loss leave the world and the link running")


def host_death(temp):
    """The host dies (a zombie goes for it, the guest is far): its link goes on through the death screen (the guest keeps getting
    the zombies, the host the guest's poses), and the host's rebirth, a level change, is followed by the guest, the bodies made again."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "7,-7,55.5,-90", "--zombies", "--zombie", "Roaming_00", "--omniscient",
                                     "Roaming_00", "--every", "40", "--input", "2600 .;2 Enter;2500 ."],
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--input", "5200 ."], 5100)
    assert "REBIRTH_Cine.wor" in host_text, "the host did not die and be reborn"
    assert gaps(guest_text, r"coop guest batch host=(\d+)") < 1500, "the host's link stopped through its death"
    assert gaps(host_text, r"coop host pose from=1 seq=\d+ sent=\d+ at=(\d+)") < 1500, "the guest's poses stopped through the host's death"
    assert re.search(r"coop guest area followed serial=1 state=\w+ map=\d+", guest_text), "the guest did not follow the host's rebirth"
    assert guest_text.count("coop guest body made for slot 1") >= 2, "the guest did not make the host's body again"
    assert host_text.count("coop host body made for player 1") == 2, "the host did not make the guest's body again"
    print("ok    the host's death does not stop the link; its rebirth is followed by the guest")


def body_series(text, pattern):
    return [m.groups() for m in re.finditer(pattern, text)]


def bodies_live(temp):
    """What each machine shows of the other player: a survivor of its own (the host's and the guest's are each picked at random, in a slice of the name database of their own), its
    torch (at the head, on and off as its owner has it), its look and turn (the head and spine follow the look within the original's
    limits, the body turns after the look is 0.8 rad off), its death (the body falls and lies, and is up again after the rebirth)."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "1300 ."],
        [*place, "--start", "7,-7,55.5,-90", "--input", "200 .;2 F;80 .;2 F;80 .;20 . 10,0;60 .;40 . 30,0;80 .;40 . 30,0;80 .;40 . -60,0;300 ."], 1300)
    own = re.search(r"coop body look applied for slot 1 family=(\S+) outfit=(\S+) shape=(\S+) head=(\S+)", guest_text)  # the host's, on the guest
    other = re.search(r"coop body look applied for slot 1 family=(\S+) outfit=(\S+) shape=(\S+) head=(\S+)", host_text)  # the guest's, on the host
    assert "coop guest survivor picked" in guest_text, "the guest was not given a survivor of its own"
    assert own and other and own.groups() != other.groups(), "both players look like the same man"
    host_pick = re.search(r"coop host survivor picked: (\d+)", host_text)
    guest_pick = re.search(r"coop guest survivor picked: (\d+)", guest_text)
    assert host_pick and guest_pick, "the host's or the guest's survivor was not picked at random"
    assert int(host_pick[1]) % 4 == 0 and int(guest_pick[1]) % 4 == 1, f"the picks are not in their players' slices: {host_pick[1]}, {guest_pick[1]}"
    print("ok    each player is a different survivor: the guest's own pick, shown as that on the host")

    torch = body_series(host_text, r"coop body torch on=(\d) at=(\S+),(\S+),(\S+)")
    assert {t[0] for t in torch} == {"0", "1"}, f"the torch's on and off did not reach the other machine: {sorted({t[0] for t in torch})}"
    assert all(1.1 < float(t[3]) < 1.9 for t in torch[2:] if t[0] == "1" and abs(float(t[3])) < 5), f"the torch is not at the body's head: {torch[2:6]}"
    print("ok    the other player's torch is at its head, on and off as its owner has it")

    alive = host_text
    fallen = re.search(r"coop body bones head=\S+,\S+,(?:0\.\d\d|-\S+) neck", host_text)  # (the zombies kill the guest at the end: a body that lies turns no more)
    if fallen:
        alive = host_text[:fallen.start()]
    facing = [(float(f), float(l)) for f, l in body_series(alive, r"coop body facing=(\S+) look=(\S+) pitch")]
    import math

    def gap(a, b):
        return abs((a - b + math.pi) % (2 * math.pi) - math.pi)

    gaps = [gap(f, l) for f, l in facing[3:]]
    assert max(gaps) > 0.4, f"the body followed every turn of the look at once: {max(gaps):.2f} rad"
    # (the series ends where the zombies kill the guest: that may fall inside its last quick turn, so the body must have caught up by one
    # of the last three samples, not necessarily the very last)
    assert any(0.3 < g < 0.8 for g in gaps) and min(gaps[-3:]) < 0.8, f"the body's turn after the look is 0.8 rad off did not show: {[round(g, 2) for g in gaps]}"
    assert len({round(f, 1) for f, _ in facing}) > 2, "the body never turned"
    print("ok    the body turns after the look is 0.8 rad off (the head and spine follow it before), as the original's third person does")


def look_bones(temp):
    """The head and the spine of the other player's body follow its look as the original's third person does it, with the pitch on the
    head and neck: with the owner looking up and down, the head bone's pitch changes by about the look's pitch (0.6 of it at least)
    while the upper spine's changes by a few degrees at most, and a look turned sideways is followed by the head before the body."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "1200 ."],
        [*place, "--start", "7,-7,55.5,-90", "--input", "200 .;60 . 0,-12;100 .;120 . 0,24;120 ."], 1100)
    import math

    rows = []  # (the look's pitch, the head bone's pitch, the upper spine's pitch) in degrees, one per trace
    pitch = None
    fallen = re.search(r"coop body bones head=\S+,\S+,(?:0\.\d\d|-\S+) neck", host_text)  # (the zombies kill the guest in the end)
    for line in (host_text[:fallen.start()] if fallen else host_text).splitlines():
        m = re.search(r"coop body facing=\S+ look=\S+ pitch=(\S+)", line)
        if m:
            pitch = float(m[1])
            continue
        m = re.search(r"coop body legs .*head=(\S+) spine=(\S+)", line)
        if m and pitch is not None:
            head = [float(v) for v in m[1].split(",")]
            spine = [float(v) for v in m[2].split(",")]
            rows.append((math.degrees(pitch), math.degrees(math.asin(max(-1, min(1, head[2])))),
                         math.degrees(math.asin(max(-1, min(1, spine[2]))))))
    level = [r for r in rows if abs(r[0]) < 3.0][3:]
    assert len(level) >= 3, f"no samples with the look level: {rows[:6]}"
    head0 = sum(r[1] for r in level) / len(level)
    spine0 = sum(r[2] for r in level) / len(level)
    up = [r for r in rows if r[0] > 40.0]
    down = [r for r in rows if r[0] < -40.0]
    assert up and down, f"the look never went up and down: {[round(r[0]) for r in rows]}"
    for name, group, sign in (("up", up, 1), ("down", down, -1)):
        settled = group[len(group) // 2:]
        head_turn = sum(sign * (r[1] - head0) for r in settled) / len(settled)
        spine_turn = max(abs(r[2] - spine0) for r in settled)
        want = 0.6 * sum(abs(r[0]) for r in settled) / len(settled)
        assert head_turn >= want, f"looking {name} the head turned {head_turn:.0f} degrees, the look {want / 0.6:.0f}"
        assert spine_turn <= 12.0, f"looking {name} the upper spine leaned {spine_turn:.0f} degrees"
    print("ok    the other player's head tilts up and down with its look (the neck a little, the upper spine hardly): the torso stays upright")


def walk_legs(temp):
    """The other player's body walks while its owner does (docs/after-finishing/coop.md 12.13): its shins swing, the two out of phase,
    while the guest walks forward, and the body stands (the legs as they were before) once the guest stops."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "1100 ."],
        [*place, "--start", "4,-5.4,55.5,90", "--input", "300 .;150 W;400 ."], 1100)
    # Each trace gives the body's walk (its speed and the stride's weight) and its shins' sights in the body's own space
    samples = []  # (the stride's weight, the speed, the left shin's sight, the right's)
    for line in host_text.splitlines():
        m = re.search(r"coop body stride speed=(\S+) blend=(\S+) phase=\S+ at=\S+ left=(\S+) right=(\S+)", line)
        if m:
            samples.append((float(m[2]), float(m[1]), [float(v) for v in m[3].split(",")], [float(v) for v in m[4].split(",")]))
    samples = samples[4:]  # (the first poses come before the idle has settled)
    assert len(samples) >= 40, f"too few body samples on the host: {len(samples)}"
    still = [x for x in samples if x[0] == 0.0 and x[1] == 0.0]
    walking = [x for x in samples if x[0] > 0.9 and x[1] > 1.0]
    assert len(still) >= 10 and len(walking) >= 4, f"the guest's walk did not show: {len(still)} still, {len(walking)} walking samples"
    rest_left = [sum(x[2][k] for x in still) / len(still) for k in range(3)]
    rest_right = [sum(x[3][k] for x in still) / len(still) for k in range(3)]

    def off(vector, rest):
        return max(abs(a - b) for a, b in zip(vector, rest))

    # the idle itself moves a little (breathing: up to 0.1); a walk moves the shins far more
    idle = max(max(off(x[2], rest_left), off(x[3], rest_right)) for x in still)
    swing = [max(off(x[2], rest_left), off(x[3], rest_right)) for x in walking]
    assert idle < 0.15, f"the legs were not still while the guest stood: {idle:.2f}"
    assert max(swing) > 0.3 and sum(1 for v in swing if v > 0.15) >= len(swing) // 2, f"the legs did not swing while the guest walked: {[round(v, 2) for v in swing]}"
    left_forward = [x[2][1] - rest_left[1] for x in walking]
    right_forward = [x[3][1] - rest_right[1] for x in walking]
    assert any(v < -0.04 for v in left_forward) or any(v < -0.04 for v in right_forward), "the legs never moved apart"
    print("ok    the other player's body walks (the legs swing in turn) while its owner does and stands when it stops")


def weapon_shown(temp):
    """The other player's weapon is shown (docs/after-finishing/coop.md 12.14): the guest holds a pistol, aims and fires, the host holds
    the bat and swings; each machine's body of the other has the weapon in its hand (the weapon's own object where the hand's bone is),
    the aim's pose while the owner aims and the wait's while it does not, hears the shot's sound at the body, and the shot reaches the
    other as an event. The guest ends first with its weapon in hand: the host drops the body and its weapon and goes on (the session
    checks the exit code)."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest",
        [*place, "--start", "-12.2,-14.278,60.92,180", "--sound", "--give", "WPN_BaseballBat_Entity",
         "--input", "150 .;40 RMB;2 RMB+LMB;100 RMB;2 RMB+LMB;100 RMB;300 ."],
        [*place, "--start", "4,-5.4,55.5,90", "--sound", "--give", "WPN_HandGunBrowningMP_Entity",
         "--input", "150 .;40 RMB;2 RMB+LMB;40 RMB;40 .;80 ."], 900)

    def weapon_rows(text):
        rows = []
        for line in text.splitlines():
            m = re.search(r"coop body weapon type=(\d+) action=(-?\d+) aiming=(\d) hand=(\S+) held=(\S+)", line)
            if m:
                rows.append((int(m[1]), int(m[2]), int(m[3]), [float(v) for v in m[4].split(",")],
                             [float(v) for v in m[5].split(",")]))
        return rows

    # the guest's pistol on the host
    rows = [r for r in weapon_rows(host_text) if r[0] == 1]
    assert rows, "the host's body of the guest never held the pistol:\n" + host_text[-600:]
    near = [r for r in rows if max(abs(a - b) for a, b in zip(r[3], r[4])) < 0.35]
    assert len(near) >= len(rows) * 0.8, f"the pistol was not in the hand: {[(r[3], r[4]) for r in rows[:3]]}"
    assert any(r[2] == 1 and r[1] == 42 for r in rows), f"the aim's pose never showed: {[(r[1], r[2]) for r in rows]}"
    # the weapon is held (the kit's wait, 39) until its owner aims, raised by 47 and let go by 48 (the firearms' 10.3): the aim's wait
    # (42) is never the pose of a body that is not aiming
    assert any(r[2] == 0 and r[1] == 39 for r in rows), f"the held weapon's wait (39) never showed: {[(r[1], r[2]) for r in rows]}"
    assert not any(r[2] == 0 and r[1] == 42 for r in rows), "the aim's wait showed while its owner was not aiming"
    assert "coop body aim transition=47 weapon=1" in host_text and "coop body aim transition=48 weapon=1" in host_text, "the raise (47) and the release (48) of the aim were not played"
    # the arms are the clip's own (no placement of ours): the hands stay at the chest and the chin, never out in the air
    assert all(1.0 < r[3][2] < 1.65 for r in rows), f"a hand strays from the chest: {sorted(r[3][2] for r in rows)[:2]} {sorted(r[3][2] for r in rows)[-2:]}"
    # the face is the idle's (the first person's clips move the jaw and the lips on their own)
    faces = [(float(m[1]), float(m[2])) for m in re.finditer(r"coop body face clip=(\S+) kept=(\S+)", host_text + guest_text)]
    assert faces and max(f[1] for f in faces) < 0.001, f"the face is moved by a weapon's clip: {max(f[1] for f in faces) if faces else None}"
    # the name over the other player's head: "Player2" for the guest on the host, "Player1" for the host on the guest
    assert "coop name tags: Player2" in host_text, "the host did not name the guest's body"
    assert "coop name tags: Player1" in guest_text, "the guest did not name the host's body"
    assert re.search(r"coop body event of=1 event=1 weapon=1", host_text), "the guest's shot did not reach the host"
    assert re.search(r"sound Wea_HandGun_Shoot", host_text), "the host did not hear the guest's shot"

    # the host's bat on the guest
    rows = [r for r in weapon_rows(guest_text) if r[0] == 6]
    assert rows, "the guest's body of the host never held the bat"
    assert re.search(r"coop body event of=0 event=1 weapon=6", guest_text), "the host's swing did not reach the guest"
    print("ok    the other player's weapon is in its hand (pistol, bat), aimed and waiting, its shot heard and shown")


def gait(temp):
    """The other player's walk and run (docs/after-finishing/coop.md 12.16): the guest walks and then runs; its body's feet stay
    where they land through each stance (the planted foot moves a millimetre between two samples, 6 frames apart, while the body moves 0.3 m), it
    steps in turn, it takes the run's gait at the run's speed, and each foot lands with a footstep sound."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--sound", "--input", "1000 ."],
        [*place, "--start", "4,-5.4,55.5,90", "--input", "300 .;200 W;60 .;150 W+LShift;300 ."], 1000)
    rows = []
    for line in host_text.splitlines():
        m = re.search(r"coop body stride speed=(\S+) blend=(\S+) phase=\S+ at=\S+ left=\S+ right=\S+ feet=(\S+) stance=(\d)(\d) steps=(\d+) run=(\S+)", line)
        if m:
            f = [float(v) for v in m[3].split(",")]
            rows.append((float(m[1]), float(m[2]), (f[:3], f[3:]), (int(m[4]), int(m[5])), int(m[6]), float(m[7])))
    assert len(rows) >= 60, f"too few samples: {len(rows)}"
    moved = []
    for a, b in zip(rows, rows[1:]):
        if a[1] < 0.95 or b[1] < 0.95 or a[0] < 1.0:
            continue
        for foot in (0, 1):
            if a[3][foot] and b[3][foot] and a[4] == b[4]:
                moved.append(((a[2][foot][0] - b[2][foot][0]) ** 2 + (a[2][foot][1] - b[2][foot][1]) ** 2) ** 0.5)
    assert len(moved) >= 12, f"too few stance samples: {len(moved)}"
    moved.sort()
    p90 = moved[int(len(moved) * 0.9)]
    assert moved[len(moved) // 2] < 0.06 and p90 < 0.15, f"a foot slid on its plant: median {moved[len(moved) // 2]:.3f} m, p90 {p90:.3f} m"
    assert max(r[4] for r in rows) - min(r[4] for r in rows) >= 8, "the feet took fewer than eight steps"
    assert any(r[5] > 0.8 and r[0] > 4.0 for r in rows), f"the run's gait never showed at the run's speed: {max(r[0] for r in rows):.1f} m/s"
    assert any(r[5] < 0.1 and 1.5 < r[0] < 3.4 for r in rows), "the walk's gait never showed"
    # the feet fall under the hips: across the way (the guest walks along y) they are about hip width apart, never wide (the idle's own is
    # 0.25 m); the first gait had them wider
    apart = sorted(abs(r[2][0][0] - r[2][1][0]) for r in rows if r[1] > 0.95 and r[0] > 1.5)
    assert apart and apart[len(apart) // 2] < 0.22 and apart[int(len(apart) * 0.9)] < 0.30, \
        f"the feet were wide apart: median {apart[len(apart) // 2]:.2f} m, p90 {apart[int(len(apart) * 0.9)]:.2f} m"
    steps = len(re.findall(r"sound PC_Fs_Male_(?:Walk|Run)", host_text))
    assert steps >= 8, f"the host heard {steps} footsteps of the guest's body"
    print("ok    the other player's feet stay planted through each stance and land with a footstep; it walks and runs by its speed")


def player_sounds(temp):
    """What a player makes is heard at its body on the other machine (docs/after-finishing/coop.md 12.15): the guest's foley and voice
    (here its first move's foley and its torch's click) come out of the host as sounds of the body."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--sound", "--input", "500 ."],
        [*place, "--start", "4,-5.4,55.5,90", "--input", "150 .;60 W;2 F;30 .;2 F;200 ."], 500)
    heard = re.findall(r"coop body sound of=1 kind=(\d) item=(\d+) kit=(\d+)", host_text)
    assert heard, "no sound of the guest's body reached the host:\n" + host_text[-400:]
    assert re.search(r"sound PC_Fol_Walk_FirstMove", host_text), "the guest's first move's foley was not heard on the host"
    print("ok    the sounds a player makes are played at its body on the other machine")


def scanner_shown(temp):
    """The other player\'s scanner is shown (docs/after-finishing/coop.md 12.14): the guest holds C, the host\'s body of it takes the
    scanner\'s take-out (350) and loop (351) with the pad in its hands (the copy of the pad\'s model linked to the third person\'s bone),
    and stands again once the guest lets go."""
    base = ["--wog", "M01M02_SafeHouseRoomSASS"]
    host_text, guest_text = session(
        temp, "host", "guest", [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "800 ."],
        [*base, "--start", "-47.7,-11.41,57.93,180", "--drc-level", "2", "--input", "150 .;60 c+w;40 c+w 30,0;100 c+w;40 c+w -60,0;100 c+w;200 ."], 800)
    actions = [int(m[1]) for m in re.finditer(r"coop body action=(\d+) kit=", host_text)]
    assert 350 in actions and 351 in actions, f"the scanner's actions never showed on the body: {sorted(set(actions))}"
    assert actions[-1] in (283, 352), f"the body did not stand again after the scan: {actions[-6:]}"
    # the game's own turns (BehaviourScanner::raisedTurns): past 1.3 rad off the body's sight the loop turns (354 / 355), then the loop again,
    # or a second turn (356 / 357); the body turns with the clip, so the angle comes back
    scan = [(float(m[1]), int(m[2])) for m in re.finditer(r"coop body scan angle=(\S+) action=(-?\d+)", host_text)]
    turns = [i for i, (_, a) in enumerate(scan) if a in (354, 355, 356, 357)]
    assert turns, f"the scanner's turn clips never played: {sorted({a for _, a in scan})}"
    assert any(a == 351 and abs(g) < 1.3 for g, a in scan[turns[0]:]), "the loop did not come back after a turn"
    assert max(abs(g) for g, _ in scan) < 3.3, "the body never caught up with the look"
    # the clip is the game's own: the head upright (no look-at or arm placement of ours on it)
    lines = host_text.splitlines()
    heads = []
    for i, l in enumerate(lines):
        if l.startswith("coop body action=351"):
            bones = next((x for x in lines[i + 1:i + 10] if x.startswith("coop body bones")), None)
            if bones:
                heads.append(float(re.search(r"head=\S+,\S+,(\S+) neck", bones)[1]))
    assert heads and all(1.5 < h < 1.75 for h in heads), f"the head is not upright in the scanner's loop: {heads}"
    # both hands stay on the pad as the clip has them, walking too (the stride's arm swing, spine lean and hips' sway are off for it)
    pads = [(float(m[1]), float(m[2])) for m in re.finditer(r"coop body scan angle=\S+ action=\d+ leftpad=(\S+) rightpad=(\S+)", host_text)]
    pads = [p for p in pads if p[0] < 2 and p[1] < 2]  # (the first frames, before the pad is placed, are far)
    assert pads and sorted(p[0] for p in pads)[len(pads) // 2] < 0.25 and max(p[0] for p in pads) < 0.7, f"the left hand is off the pad: {max(p[0] for p in pads) if pads else None}"
    assert max(float(m[1]) for m in re.finditer(r"coop body stride speed=(\S+)", host_text)) > 0.3, "the body did not walk while it scanned"
    print("ok    the other player\'s scanner is shown: its take-out and its loop while the owner holds it, the body standing after")


def shove_shown(temp):
    """The other player's empty-handed shove (docs/after-finishing/coop.md 12.17): the guest shoves twice with nothing in its hands; the host's
    body of it keeps its hips, head and spine (the first person's clip, played raw, sank the body and spun the arms), thrusts both hands
    ahead along the look and draws them back, stands again after each (the empty-handed clip never ends by itself), and the second shove
    shows as the first did."""
    place = ["--wog", WOG]
    host_text, guest_text = session(temp, "host", "guest", [*place, *HOST_SHOVE_START],
                                    [*place, *SHOVE_START, "--input", "122 .;5 LMB;100 .;5 LMB;250 ."], 520)
    events = re.findall(r"coop body event of=1 event=3 weapon=0 argument=\d+", host_text)
    assert len(events) >= 2, f"the guest's shoves did not both reach the host's body of it: {len(events)}"
    frames = [[float(x) for x in m.groups()] for m in re.finditer(
        r"coop body shove hips=(\S+) head=(\S+) right=(\S+),(\S+),(\S+) left=(\S+),(\S+),(\S+)", host_text)]
    assert frames, "no shove was shown on the body"
    assert min(f[0] for f in frames) > 0.6 and min(f[1] for f in frames) > 1.3, f"the body sinks in a shove: hips {min(f[0] for f in frames)}, head {min(f[1] for f in frames)}"
    assert max(max(f[3], f[6]) for f in frames) > 0.3, "the hands never thrust ahead"
    assert all(abs(f[2]) < 0.6 and abs(f[5]) < 0.6 and f[4] > 0.8 and f[7] > 0.8 for f in frames), "a hand strays from the chest"
    # (each shove is an episode of frames of its own, and the body is standing after the last)
    actions = [int(m[1]) for m in re.finditer(r"coop body action=(\d+) kit=", host_text)]
    assert actions and actions[-1] == 283, f"the body stays in the shove's action: {actions[-6:]}"
    assert len(frames) < 200, f"the shove does not end by itself: {len(frames)} frames"
    print("ok    the other player's empty-handed shove: hands thrust and drawn back on a body that keeps its hips and head, over after each")


def death_shown(temp):
    """A player's death is shown on the other machine (the body falls, with the health 0 so the zombies take it for a corpse) and its
    rebirth stands it up again, in the look of the survivor it was reborn as; both ways round."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]

    def head_heights(text):
        return [float(m[0]) for m in body_series(text, r"coop body bones head=\S+,\S+,(\S+) neck")]

    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00",
                                     "--omniscient", "Roaming_00", "--every", "40", "--input", "3200 ."],
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", "2200 .;2 Enter;1000 ."], 3200)
    heights = head_heights(host_text)
    low = [i for i, h in enumerate(heights) if h < 0.4]
    assert low, f"the guest's death was not shown on the host: {[round(h, 2) for h in heights[::6]]}"
    assert heights[-1] > 1.45 and low[-1] < len(heights) - 1, "the guest's body did not stand up again after its rebirth"
    assert "coop body look changed" in host_text or host_text.count("coop body look applied") >= 2, "the reborn guest kept its old look"
    print("ok    a guest's death is shown on the host (the body lies) and its rebirth stands it up as its new survivor")

    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "7,-7,55.5,-90", "--zombies", "--zombie", "Roaming_00", "--omniscient",
                                     "Roaming_00", "--every", "40", "--input", "2600 .;2 Enter;1500 ."],
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--input", "4300 ."], 4100)
    heights = head_heights(guest_text)
    assert any(h < 0.4 for h in heights), f"the host's death was not shown on the guest: {[round(h, 2) for h in heights[::6]]}"
    print("ok    the host's death is shown on the guest too")


def door_states(temp):
    """The host opens a door, the guest closes it (its use goes to the host) and opens it again: each machine's copy of the door goes
    through the same states and shows the same prompt (Open, Close) at each step, which the guest's own copy never did when only the
    host's door moved. (The host opening it again from where it stood is not scripted: the headless player's first use stays the current
    interaction, in single player too.)"""
    base = ["--wog", "M06_PalacetoPalaceSAS1", "--every", "20", "--doors"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*base, "--start", "-301.137,51.2,6.0,90", "--input", "60 .;2 E;760 ."],
                                    [*base, "--start", "-301.137,54.9,6.0,-90", "--input", "260 .;2 E;300 .;2 E;300 ."], 860)

    def sequence(text, who):
        rows = re.findall(rf"coop {who} door key=AFD0DB31 state=(\d+) prompt=(\w*)", text)
        out = []
        for state, prompt in rows:
            if state in ("10", "11", "12", "6") and (not out or out[-1] != (state, prompt)):
                out.append((state, prompt))
        return out

    host, guest = sequence(host_text, "host"), sequence(guest_text, "guest")
    want = [("10", "CLOSE"), ("12", "CLOSE"), ("11", "OPEN"), ("6", "OPEN"), ("10", "CLOSE"), ("12", "CLOSE")]
    assert re.search(r"coop guest use sent key=AFD0DB31 tag=0", guest_text), "the guest's close was not sent"
    # (the guest's copy may be a state ahead or behind a frame; what each shows between its steps is the host's)
    assert host[-len(want):] == want, f"the host's door went {host}"
    assert guest[-len(want):] == want, f"the guest's door went {guest}, the host's {host}"
    print("ok    a door the host opens, the guest closes and opens again goes through the same states with the same prompt on both")


def shelf_states(temp):
    """A shelf pulled by one player blocks the door on both machines: the host pulls it and the guest's copy of the lock follows; the guest
    pulls it (the lock's change goes to the host), the host's door refuses to open while it blocks and opens once the guest pulls it back."""
    base = ["--wog", "M01M02_SafeHouseRoomSASS", "--every", "20", "--commodes", "--interact"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "30 .;2 Q;250 .;2 Q;260 ."],
                                    [*base, "--start", "-65.0,9.6,57.924,-90", "--input", "560 ."], 560)
    ons = [m for m in re.findall(r"commode (?:state|moves) PFB_GPE_Shelves\(\$DAD\)\.obj of \S+ at \S+ sight \S+ on (\d)", guest_text)]
    assert "1" in ons and ons[-1] == "0", f"the host's pull of the shelf did not reach the guest's lock: {sorted(set(ons))}, last {ons[-1:]}"
    print("ok    a shelf the host pulls blocks the door on the guest too, and pulled back frees it")

    host_text, guest_text = session(temp, "host", "guest",
                                    [*base, "--start", "-63.0,5.0,57.924,90", "--input", "320 .;2 E;240 .;2 E;300 ."],
                                    [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "30 .;2 Q;250 .;2 Q;260 ."], 860)
    requests = re.findall(r"coop host lock request from=1 key=DAD02845 lock=2 on=(\d)", host_text)
    assert requests[:2] == ["1", "0"], f"the guest's pulls did not reach the host: {requests}"
    first_open = host_text.find("coop host door key=DAD02845 state=10")
    unblocked = [m.start() for m in re.finditer(r"coop host lock request from=1 key=DAD02845 lock=2 on=0", host_text)]
    assert first_open > 0, "the host's door never opened"
    assert unblocked and first_open > unblocked[0], "the host's door opened while the guest's shelf blocked it"
    assert "coop guest door key=DAD02845 heard state=10" in guest_text, "the guest was not told the door opened"
    print("ok    a shelf the guest pulls blocks the host's door until the guest pulls it back; then the host opens it, and the guest hears it")


def main():
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-coop-world-") as temp:
        temp = Path(temp)
        for name in ("host", "guest"):
            (temp / name).mkdir()
        host_text, guest_text = session(temp, "host", "guest", ["--wog", WOG, *HOST_SHOVE_START],
                                        ["--wog", WOG, *SHOVE_START, "--input", "122 .;5 LMB;300 ."], 430)
    hits = re.findall(r"coop guest hit sent key=(\w+) type=(\S+) damage=(\S+)", guest_text)
    assert hits, "the guest's shove never reached the zombie it was sent to:\n" + guest_text[-800:]
    received = re.findall(r"coop host hit from=1 key=(\w+) type=(\S+) damage=(\S+) delivered=(\d)", host_text)
    assert received and all(r[3] == "1" for r in received), f"the host did not deliver the hit: {received}"
    assert [h[0] for h in hits][0] == received[0][0] and hits[0][1] == received[0][1], "the host got another hit"
    print("ok    the guest's hit on a zombie goes to the host, which delivers it as a hit of the guest's body")
    assert re.search(r"coop body event of=1 event=3 weapon=\d+ argument=\d+", host_text), "the guest's shove did not show on the host's body of it"
    print("ok    the guest's shove (the arms' push) shows on the host's body of the guest")

    # the zombie reacts on the host (its action changes just after the hit), and the guest shows that reaction
    key = hits[0][0]
    host_actions = [(int(m[1]), int(m[2])) for m in re.finditer(r"coop host zombie t=(\d+) key=%s n=0 .* action=(-?\d+)" % key, host_text)]
    guest_actions = [(float(m[1]), int(m[2])) for m in re.finditer(r"coop guest zombie tick=\d+ shown=(\S+) key=%s n=0 .* action=(-?\d+)" % key, guest_text)]
    assert host_actions and guest_actions, "no states of the hit zombie"
    assert len({a for _, a in host_actions}) > 1, "the zombie never changed its action on the host"
    shown = {a for _, a in guest_actions}
    assert len(shown) > 1 and shown <= {a for _, a in host_actions}, "the guest shows other actions than the host's"
    print("ok    the zombie reacts on the host and the guest shows the host's reaction")
    with tempfile.TemporaryDirectory(prefix="zd-coop-door-") as temp:
        door_world(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-use-") as temp:
        door_use(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-exec-") as temp:
        exec_replay(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-target-") as temp:
        zombie_target(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-hurt-") as temp:
        zombie_hurts(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-area-") as temp:
        area_follow(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-rebirth-") as temp:
        guest_rebirth(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-sync-") as temp:
        zombie_sync(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-pause-") as temp:
        pause_and_focus(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-hostdeath-") as temp:
        host_death(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-weapon-") as temp:
        weapon_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-") as temp:
        scanner_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-gait-") as temp:
        gait(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-sounds-") as temp:
        player_sounds(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-shove-") as temp:
        shove_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-doors-") as temp:
        door_states(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-shelves-") as temp:
        shelf_states(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-bodies-") as temp:
        bodies_live(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-looks-") as temp:
        look_bones(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-walk-") as temp:
        walk_legs(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-death-") as temp:
        death_shown(Path(temp))


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
