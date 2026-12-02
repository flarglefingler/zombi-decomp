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
    # (the host outlives the guest: it starts its level before the guest's survivor kit is in, and a host that ends first loses what it sent last)
    host_text, guest_text = session(temp, "host", "guest", [*place, "--input", "900 ."], [*place, "--input", "300 ."], 900)
    host_ids = re.findall(r"coop host exec id=(\w+)", host_text)
    found_ids = re.findall(r"coop guest exec id=(\w+) found=1", guest_text)
    missing = len(re.findall(r"coop guest exec id=\w+ found=0", guest_text))
    assert len(host_ids) > 100, f"the host ran few execs: {len(host_ids)}"
    # (every exec the host ran up to the last one the guest heard of, before the guest's script ended: one or two may be in flight)
    # (the guest hears them in order: the host's list is walked along the guest's, an exec of the host's the walk passes over is one the guest
    # did not run; the same exec can run again, so ids repeat)
    i = 0
    skipped = 0
    for x in found_ids:
        while i < len(host_ids) and host_ids[i] != x:
            i += 1
            skipped += 1
        i += 1
    sent = min(i, len(host_ids))
    found = sent - skipped
    assert sent > 100 and missing == 0 and sent - 2 <= found <= sent, f"the guest found {found} of the host's {sent} execs ({missing} unknown)"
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
    """The values of a body's trace lines, but not while it plays what its owner's third-person puppet plays (the wake-up lying in a bed, a
    kneel: docs/after-finishing/coop.md 12.19), which is not a standing body's pose."""
    out = []
    shared = False
    for line in text.splitlines():
        m = re.match(r"coop body third-person action=(-?\d+)", line)
        if m:
            shared = m[1] != "-1"
            continue
        if not shared:
            found = re.search(pattern, line)
            if found:
                out.append(found.groups())
    return out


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
    assert host_pick[1] != guest_pick[1], f"both players picked the same entry: {host_pick[1]}"
    print("ok    each player is a different survivor: the guest's own pick, shown as that on the host")

    torch = body_series(host_text, r"coop body torch on=(\d) at=(\S+),(\S+),(\S+)")
    assert {t[0] for t in torch} == {"0", "1"}, f"the torch's on and off did not reach the other machine: {sorted({t[0] for t in torch})}"
    assert all(1.1 < float(t[3]) < 1.9 for t in torch[2:] if t[0] == "1" and abs(float(t[3])) < 5), f"the torch is not at the body's head: {torch[2:6]}"
    print("ok    the other player's torch is at its head, on and off as its owner has it")

    alive = host_text
    fallen = re.search(r"coop body bones head=\S+,\S+,(?:0\.\d\d|-\S+) neck", host_text)  # (the zombies kill the guest at the end: a body that lies turns no more)
    if fallen:
        alive = host_text[:fallen.start()]
    falling = re.search(r"coop body action=2 ", alive)  # (the fall's own clip comes before the bones' trace, every 30 frames, sees it lie)
    if falling:
        alive = alive[:falling.start()]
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
    shared = False  # (not while it plays its owner's third-person action: the wake-up lies in a bed)
    hit = False
    for line in host_text.splitlines():
        if line.startswith("coop host damage sent to=1 "):
            hit = True  # (a zombie that reaches the guest pushes it about: its feet step again, coop.md 12.21)
        third = re.match(r"coop body third-person action=(-?\d+)", line)
        if third:
            shared = third[1] != "-1"
        m = re.search(r"coop body stride speed=(\S+) blend=(\S+) phase=\S+ at=\S+ left=(\S+) right=(\S+)", line)
        if m and not shared:
            samples.append((float(m[2]), float(m[1]), [float(v) for v in m[3].split(",")], [float(v) for v in m[4].split(",")], hit))
    samples = samples[4:]  # (the first poses come before the idle has settled)
    assert len(samples) >= 40, f"too few body samples on the host: {len(samples)}"
    still = [x for x in samples if x[0] == 0.0 and x[1] == 0.0 and not x[4]]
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


def aim_arms(temp):
    """The other player's aimed arms through the whole pitch (docs/after-finishing/coop.md 12.21, item D): the guest aims a pistol, a
    shotgun and the bat and sweeps its look from all the way down to all the way up and back. On the host's body of it the weapon's
    forward follows the look's pitch, the hands stay ahead of the shoulders, the shoulder joints stay where the body has them (aiming up
    swung them back into the head and the arms behind it: 40 cm), the elbows bend within 0 to 145 degrees and the hands stay within the arms'
    reach."""
    import math
    import statistics
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    sweep = "150 .;30 RMB;40 RMB 0,-60;240 RMB 0,6;240 RMB 0,-6;60 RMB;100 ."
    for weapon, gun in (("WPN_HandGunBrowningMP_Entity", True), ("WPN_ShotGun01_Entity", True), ("WPN_BaseballBat_Entity", False)):
        (temp / weapon).mkdir()
        host_text, _ = session(temp / weapon, "host", "guest", [*place, "--start", "7,-7,55.5,-90", "--input", "860 ."],
                               [*place, "--start", "4,-5.4,55.5,90", "--give", weapon, "--input", sweep], 860)
        rows = []
        for m in re.finditer(r"coop body arms points=(\S+) look=(\S+) shoulders=(\S+) elbows=(\S+) hands=(\S+) facing=(\S+)", host_text):
            v = [[float(x) for x in g.split(",")] for g in m.groups()]
            rows.append(dict(points=v[0], look=v[1], shoulders=(v[2][0:3], v[2][3:6]), elbows=(v[3][0:3], v[3][3:6]),
                             hands=(v[4][0:3], v[4][3:6]), facing=v[5]))
        rows = rows[20:]  # (the arms on their way to the aim)
        assert len(rows) > 300, f"{weapon}: too few aimed frames ({len(rows)})"
        pitch = lambda d: math.degrees(math.asin(max(-1.0, min(1.0, d[2] / max(1e-6, math.hypot(*d))))))
        looks = [pitch(r["look"]) for r in rows]
        assert min(looks) < -55 and max(looks) > 55, f"{weapon}: the look did not sweep the pitch: {min(looks):.0f}..{max(looks):.0f}"
        level = [r for r, p in zip(rows, looks) if abs(p) < 10]
        assert level, f"{weapon}: no level aim"
        sub = lambda a, b: [x - y for x, y in zip(a, b)]
        dot = lambda a, b: sum(x * y for x, y in zip(a, b))
        def flat(r):
            f = r["facing"]
            n = math.hypot(f[0], f[1])
            return [f[0] / n, f[1] / n, 0.0]
        rest = [statistics.median(r["shoulders"][s][k] for r in level) for s in (0, 1) for k in (0, 1, 2)]
        worst_shift = worst_reach = worst_pitch = 0.0
        worst_back = 1.0
        flexions = ([], [])
        for r, p in zip(rows, looks):
            ahead = flat(r)
            for side in (0, 1):
                shoulder, elbow, hand = r["shoulders"][side], r["elbows"][side], r["hands"][side]
                worst_shift = max(worst_shift, math.dist(shoulder, rest[3 * side:3 * side + 3]))
                worst_back = min(worst_back, dot(sub(hand, shoulder), ahead))
                upper, fore = sub(elbow, shoulder), sub(hand, elbow)
                flexions[side].append(math.degrees(math.acos(max(-1.0, min(1.0, dot(upper, fore) / (math.hypot(*upper) * math.hypot(*fore)))))))
                worst_reach = max(worst_reach, math.hypot(*sub(hand, shoulder)) - math.hypot(*upper) - math.hypot(*fore))
        # the weapon against the look once the look has held still (the arms follow a turn at their own rate)
        for i in range(20, len(rows)):
            if gun and max(looks[i - 20:i + 1]) - min(looks[i - 20:i + 1]) < 1.5:
                worst_pitch = max(worst_pitch, abs(pitch(rows[i]["points"]) - looks[i]))
        name = weapon.split("_")[1]
        least_flex = min(min(f) for f in flexions)
        most_flex = max(max(f) for f in flexions)
        # the elbows are the clip's (the first person's: the shotgun's folds the trigger arm 155 degrees with the hand at the shoulder,
        # coop.md 12.21): the pitch turns the arm at the shoulder and bends no elbow
        flex_spread = max(max(f) - min(f) for f in flexions)
        print(f"  {name}: look {min(looks):.0f}..{max(looks):.0f} deg; weapon off the look's pitch at most {worst_pitch:.1f} deg; "
              f"shoulders moved at most {100 * worst_shift:.1f} cm; hands ahead of the shoulders at least {100 * worst_back:.1f} cm; "
              f"elbow flexion {least_flex:.0f}..{most_flex:.0f} deg (changed by at most {flex_spread:.1f}); reach past the arm "
              f"{100 * worst_reach:.2f} cm")
        # (a shoulder joint rises and moves with the shoulder blade as the arm goes up, by up to about 10 cm)
        assert worst_shift < 0.12, f"{name}: the shoulders are swung off the body ({100 * worst_shift:.1f} cm) as the aim pitches"
        assert worst_back > -0.05, f"{name}: a hand went behind its shoulder ({100 * worst_back:.1f} cm) as the aim pitches"
        assert flex_spread < 3.0 and least_flex >= 0.0, f"{name}: the pitch bends an elbow ({flex_spread:.1f} degrees)"
        assert most_flex <= 145.0 or name == "ShotGun01", f"{name}: an elbow bends {most_flex:.0f} degrees"
        assert worst_reach < 0.01, f"{name}: a hand is past its arm's reach ({100 * worst_reach:.2f} cm)"
        if gun:
            assert worst_pitch < 8.0, f"{name}: the weapon's pitch is {worst_pitch:.1f} degrees off the look's"
    print("ok    the other player's aimed arms follow the look from all the way down to all the way up, the shoulders on the body")


def name_tags(temp):
    """The name tags (docs/after-finishing/coop.md 12.20): the two players start 3 m apart in one room, each machine names the other's body
    (the host's 'Player1', the guest's 'Player2'); the guest walks out of the room and the host's tag of it goes as the walls come between,
    while it is still well within the tag's 40 m reach (the zombies' sight ray: no tag through a wall)."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--start", "7,-7,55.5,-90", "--input", "900 ."],
                                    [*place, "--start", "4,-5.4,55.5,90", "--input", "200 .;300 W;400 ."], 900)
    assert "coop name tags: Player2" in host_text, "the host did not name the guest's body"
    assert "coop name tags: Player1" in guest_text, "the guest did not name the host's body"
    sight = [(int(m[1]), float(m[2])) for m in re.finditer(r"coop name tag of slot 1: seen=(\d) distance=(\S+)", host_text)]
    first = next((i for i, (seen, _) in enumerate(sight) if seen), None)
    assert first is not None, "the host never saw the guest's head"
    hidden = [d for seen, d in sight[first + 1:] if not seen]
    assert hidden and min(hidden) < 30.0, f"the tag did not go behind the walls within its reach: {sight}"
    print(f"ok    each machine names the other's body, and the tag goes when a wall comes between ({min(hidden):.1f} m away, within the 40 m reach)")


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
    # aimed, the pistol points along the look (the arms take the clip's chest, which holds the first person's camera level); held, its wait
    # (the normal one, not the breathless) plays and is not stuck on a frame
    aims = []
    for line in host_text.splitlines():
        m = re.search(r"coop body weapon type=1 action=42 aiming=1 .* points=(\S+),(\S+),(\S+) look=(\S+),(\S+),(\S+)", line)
        if m:
            v = [float(x) for x in m.groups()]
            aims.append(v[0] * v[3] + v[1] * v[4] + v[2] * v[5])
    assert aims and min(aims) > 0.9, f"the aimed pistol does not point along the look: {aims[:4]}"
    held = [tuple(r[3]) for r in rows if r[2] == 0 and r[1] == 39]
    assert len(set(held)) > 1, "the held wait is stuck on one frame"
    # the face is the idle's (the first person's clips move the jaw and the lips on their own)
    faces = [(float(m[1]), float(m[2])) for m in re.finditer(r"coop body face clip=(\S+) kept=(\S+)", host_text + guest_text)]
    assert faces and max(f[1] for f in faces) < 0.001, f"the face is moved by a weapon's clip: {max(f[1] for f in faces) if faces else None}"
    # the name over the other player's head: "Player2" for the guest on the host, "Player1" for the host on the guest
    assert re.search(r"coop body event of=1 event=1 weapon=1", host_text), "the guest's shot did not reach the host"
    assert re.search(r"sound Wea_HandGun_Shoot", host_text), "the host did not hear the guest's shot"

    # the host's bat on the guest
    rows = [r for r in weapon_rows(guest_text) if r[0] == 6]
    assert rows, "the guest's body of the host never held the bat"
    assert re.search(r"coop body event of=0 event=1 weapon=6", guest_text), "the host's swing did not reach the guest"
    print("ok    the other player's weapon is in its hand (pistol, bat), aimed and waiting, its shot heard and shown")


def gait(temp):
    """The other player's walk and run (docs/after-finishing/coop.md 12.16, 12.21): the guest goes at the normal speed, runs, then walks
    crouched; its body's feet stay where they land through each stance (the planted foot moves a millimetre between two samples, 6 frames
    apart, while the body moves 0.3 m), it steps in turn, it walks below 2.1 m/s and jogs at the normal speed (3 m/s: a walker of this
    leg breaks into a run above about 2 m/s), its cadence is a jog's and a run's (140 to 180 steps a minute at 3 m/s, 160 to 195 at the
    run's 4.9), and each foot lands with a footstep sound."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--sound", "--input", "1300 ."],
        [*place, "--start", "4,-5.4,55.5,90", "--input", "300 .;200 W;60 .;150 W+LShift;60 .;250 W+LCtrl;300 ."], 1300)
    rows = []
    for line in host_text.splitlines():
        m = re.search(r"coop body stride speed=(\S+) blend=(\S+) phase=(\S+) at=(\S+),(\S+) left=\S+ right=\S+ feet=(\S+) stance=(\d)(\d) steps=(\d+) run=(\S+)", line)
        if m:
            f = [float(v) for v in m[6].split(",")]
            rows.append((float(m[1]), float(m[2]), (f[:3], f[3:]), (int(m[7]), int(m[8])), int(m[9]), float(m[10]), float(m[3]),
                         (float(m[4]), float(m[5]))))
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
    assert any(r[5] > 0.8 and r[0] > 4.3 for r in rows), f"the run's gait never showed at the run's speed: {max(r[0] for r in rows):.1f} m/s"
    assert any(r[5] > 0.8 and 2.6 < r[0] < 3.6 for r in rows), "the normal speed is not a jog"
    assert any(r[5] < 0.1 and 0.8 < r[0] < 2.1 for r in rows), "the walk's gait never showed (crouched)"
    # the cadence: steps a minute from the phase's advance between two samples (6 frames at 60 a second; a cycle is two steps)
    def cadence(low, high):
        rates = [120.0 * ((b[6] - a[6]) % 1.0) / 0.1 for a, b in zip(rows, rows[1:]) if a[1] > 0.95 and b[1] > 0.95 and a[5] > 0.9 and low < a[0] < high and low < b[0] < high]
        return sorted(rates)[len(rates) // 2] if rates else None
    jog, run = cadence(2.6, 3.6), cadence(4.3, 6.0)
    assert jog and 140 <= jog <= 180, f"the jog's cadence is not a jog's: {jog} steps a minute"
    assert run and 160 <= run <= 195, f"the run's cadence is not a run's: {run} steps a minute"
    # the feet fall under the hips: across the way (the guest walks along y) they are about hip width apart, never wide (the idle's own is
    # 0.25 m); the first gait had them wider
    # (across the way the body moves between two samples: the crouched walk may slide along a wall)
    apart = []
    for a, b in zip(rows, rows[1:]):
        way = (b[7][0] - a[7][0], b[7][1] - a[7][1])
        length = (way[0] ** 2 + way[1] ** 2) ** 0.5
        if b[1] > 0.95 and b[0] > 1.5 and length > 0.05:
            d = (b[2][0][0] - b[2][1][0], b[2][0][1] - b[2][1][1])
            apart.append(abs(d[0] * way[1] - d[1] * way[0]) / length)
    apart.sort()
    assert apart and apart[len(apart) // 2] < 0.22 and apart[int(len(apart) * 0.9)] < 0.30, \
        f"the feet were wide apart: median {apart[len(apart) // 2]:.2f} m, p90 {apart[int(len(apart) * 0.9)]:.2f} m"
    steps = len(re.findall(r"sound PC_Fs_Male_(?:Walk|Run)", host_text))
    assert steps >= 8, f"the host heard {steps} footsteps of the guest's body"
    print(f"ok    the other player's feet stay planted through each stance and land with a footstep; it walks crouched, jogs at the normal speed ({jog:.0f} steps a minute) and runs ({run:.0f})")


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
        temp, "host", "guest", [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "1800 ."],
        [*base, "--start", "-47.7,-11.41,57.93,180", "--drc-level", "2", "--input", "150 .;60 c+w;40 c+w 30,0;100 c+w;40 c+w -60,0;100 c+w;200 ."], 1800)
    actions = [int(m[1]) for m in re.finditer(r"coop body action=(\d+) kit=", host_text)]
    assert 350 in actions and 351 in actions, f"the scanner's actions never showed on the body: {sorted(set(actions))}"
    assert actions[-1] in (283, 352), f"the body did not stand again after the scan: {actions[-6:]}"
    # the scanner is played as its owner's third-person puppet plays it (the game's own clips, its turns 354 to 357 included) and the body is
    # turned so that the pad points where its owner looks through it (scanner_live measures it closely)
    scan = [m.groups() for m in re.finditer(r"coop body scan angle=(\S+) action=(\d+) owner=(-?\d+) leftpad=\S+ rightpad=\S+ yaw=(\S+) owneryaw=(\S+) weapon=(\d+)", host_text)]
    assert scan, "the scanner's actions never showed on the body"
    owned = [r for r in scan if int(r[2]) >= 350]
    assert owned and sum(r[1] == r[2] for r in owned) >= 0.8 * len(owned), "the body does not play its owner's scanner clips"
    assert any(int(r[2]) in (354, 355, 356, 357) for r in scan), "the owner never turned with the scanner's turn clips"
    assert all(r[5] == "0" for r in scan), "the weapon stayed in the hand while the pad was out"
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
    # (held: the loop and the turns; the take-out and the take-in move the pad to and from the hands)
    pads = [(float(m[2]), float(m[3])) for m in re.finditer(r"coop body scan angle=\S+ action=(\d+) owner=-?\d+ leftpad=(\S+) rightpad=(\S+)", host_text) if int(m[1]) in (351, 354, 355, 356, 357)]
    pads = [p for p in pads if p[0] < 2 and p[1] < 2]  # (the first frames, before the pad is placed, are far)
    # (the pad's origin is at the right hand's grip: the left hand holds its other side, about 0.13 m off, as the clip has it)
    assert pads and sorted(p[0] for p in pads)[len(pads) // 2] < 0.2 and max(p[0] for p in pads) < 0.5, f"the left hand is off the pad: {sorted(p[0] for p in pads)[len(pads) // 2] if pads else None}"
    assert max(float(m[1]) for m in re.finditer(r"coop body stride speed=(\S+)", host_text)) > 0.3, "the body did not walk while it scanned"
    print("ok    the other player\'s scanner is shown: its take-out and its loop while the owner holds it, the body standing after")


def scanner_live(temp):
    """The other player's scanner is held as its owner holds it (docs/after-finishing/coop.md 12.21): the guest raises the scanner, stands,
    then whips its look round both ways. On the host's body of it the loop (351) plays on (its clock goes round, the pad moves with it), the
    left hand stays on the pad, the pad does not shake (the second difference of its place against the body, frame to frame, in the loop
    and the turns), and the pad's flat forward is on the look the owner has through it, at any angle, within a few degrees."""
    import math
    import statistics
    base = ["--wog", "M01M02_SafeHouseRoomSASS"]
    host_text, guest_text = session(
        temp, "host", "guest", [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "1500 ."],
        [*base, "--start", "-47.7,-11.41,57.93,180", "--drc-level", "2", "--input", "150 .;60 c;200 c;100 c 20,0;100 c -25,0;100 c 40,0;100 c;200 ."], 1500)
    rows = []
    for m in re.finditer(r"coop body scan angle=\S+ action=(\d+) owner=-?\d+ leftpad=(\S+) rightpad=\S+ yaw=\S+ owneryaw=\S+ weapon=\d+ pad=(\S+),(\S+),(\S+) lookyaw=(\S+) ratio=(\S+)", host_text):
        if float(m[2]) < 2:  # (the first frames, before the pad is placed, are far)
            rows.append((int(m[1]), float(m[2]), (float(m[3]), float(m[4]), float(m[5])), float(m[6]), float(m[7])))
    held = [r for r in rows if r[0] in (351, 354, 355, 356, 357)]
    assert len(held) > 200, f"the scanner was not held long enough to judge: {len(held)} frames"
    # the loop plays on: its clock goes round and the pad moves with it
    loop = [r for r in rows if r[0] == 351]
    ratios = [r[4] for r in loop]
    assert loop and max(ratios) - min(ratios) > 0.5, f"the scanner's loop is stuck: its clock stays within {min(ratios):.3f}..{max(ratios):.3f}"
    moving = sum(1 for a, b in zip(loop, loop[1:]) if max(abs(x - y) for x, y in zip(a[2], b[2])) > 0.0002)
    assert moving > 0.3 * (len(loop) - 1), f"the pad stands still in the loop: it moves in {100 * moving // max(1, len(loop) - 1)}% of the frames"
    # the left hand holds the pad's other side
    left = statistics.median(r[1] for r in held)
    assert left < 0.2, f"the left hand is off the pad: {left:.3f} m from it"
    # no shake: the second difference of the pad's place against the body (a smooth path has almost none)
    shake = sorted(max(abs(a - 2 * b + c) for a, b, c in zip(r1[2], r2[2], r3[2])) for r1, r2, r3 in zip(held, held[1:], held[2:]) if r1[0] == r2[0] == r3[0])
    assert shake[len(shake) // 2] < 0.005 and shake[int(len(shake) * 0.95)] < 0.05, f"the pad shakes: second difference median {shake[len(shake) // 2]:.4f} m, p95 {shake[int(len(shake) * 0.95)]:.4f} m"
    # the pad's flat forward (the way from the body to it) is on the look, at any angle (the look went more than a full turn round)
    looks = [r[3] for r in held]
    swept = sum(abs(math.remainder(b - a, 2 * math.pi)) for a, b in zip(looks, looks[1:]))
    assert swept > 2 * math.pi, f"the look did not go round: {swept:.2f} rad"
    errors = sorted(abs(math.remainder(math.atan2(r[2][1], r[2][0]) - r[3], 2 * math.pi)) for r in held)
    assert errors[int(len(errors) * 0.95)] < 0.15 and errors[-1] < 0.25, f"the pad is off the look: p95 {errors[int(len(errors) * 0.95)]:.3f} rad, most {errors[-1]:.3f} rad"
    print(f"ok    the other player's scanner is held live: the loop plays on, the left hand on the pad ({left:.3f} m), no shake (p95 {shake[int(len(shake) * 0.95)]:.4f} m), the pad on the look (p95 {errors[int(len(errors) * 0.95)]:.3f} rad) through {swept:.1f} rad of turning")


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


def survivors_kits(temp):
    """Each player's survivor is settled and told before the level's kits are chosen (docs/after-finishing/coop.md 12.19): a guest's own
    survivor's family kit and voice kit are loaded (a woman has a woman's voice kit), the other player's family kit is loaded too (its body
    has its clothes and not the casual man's), the two are different entries, and what its owner's third-person puppet plays (the start's
    wake-up here) is played by the other machine's body of it."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "300 ."],
                                    [*place, "--start", "7,-7,55.5,-90", "--input", "300 ."], 300)
    for name, text in (("host", host_text), ("guest", guest_text)):
        own = re.search(r"coop survivor of player \d \(own\): entry=(\d+) family=(\d+) template=(\d) voice=(\d)", text)
        assert own, f"the {name} settled no survivor before its kits"
        kits = re.search(r"coop own kits: family kit=([0-9A-F]+) voice kit=([0-9A-F]+)", text)
        assert kits and int(kits[1], 16) != 0 and int(kits[2], 16) != 0, f"the {name}'s own family or voice kit is not loaded: {kits and kits.groups()}"
        assert re.search(r"coop kit of family \d+ for player \d: [0-9A-F]{8}", text), f"the {name} loaded no kit for the other player's family"
    entries = {re.search(r"entry=(\d+)", re.search(r"coop survivor of player \d \(own\):[^\n]*", t)[0])[1] for t in (host_text, guest_text)}
    assert len(entries) == 2, "both players have the same survivor"
    # what each machine's body of the other wears is what the other's own puppet wears (all of the look, colours and accessory too)
    for name, mine, theirs in (("host", host_text, guest_text), ("guest", guest_text, host_text)):
        own = re.findall(r"coop own look (family=\S+ outfit=\S+ shape=\S+ head=\S+ skin=\S+ body=\S+ acc=\S+ hat=\S+)", mine)
        shown = re.findall(r"coop body look applied for slot \d+ (family=\S+ outfit=\S+ shape=\S+ head=\S+ skin=\S+ body=\S+ acc=\S+ hat=\S+)", theirs)
        assert own and shown and own[-1] == shown[-1], f"the {name}'s look is not what the other machine shows of it: {own[-1:]} / {shown[-1:]}"
    sent = re.findall(r"coop own third-person action=(\d+)", host_text)
    seen = re.findall(r"coop body third-person action=(\d+)", guest_text)
    # (what the third-person puppet plays at the start varies: when it played something, the other machine's body played it too)
    assert not sent or (seen and set(seen) & set(sent)), f"the other machine's body did not play what its owner's third-person puppet did: {sent} / {seen}"
    print("ok    each player's survivor is settled before the kits: its family and voice kits are loaded, the other's family kit too, and the third-person actions are shared")


def scanner_weapon(temp):
    """The other player's weapon is put away while it scans (docs/after-finishing/coop.md 12.20, as the game lowers it): a guest with a pistol
    raises the scanner; the host's body of it has no weapon while the pad is out and takes the pistol out again after."""
    base = ["--wog", "M01M02_SafeHouseRoomSASS"]
    host_text, guest_text = session(
        temp, "host", "guest", [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "1500 ."],
        [*base, "--start", "-47.7,-11.41,57.93,180", "--drc-level", "2", "--give", "WPN_HandGunBrowningMP_Entity", "--input", "150 .;60 c;200 ."], 1500)
    # the weapon is put away while the pad is out (the game lowers it) and taken out again after
    scan = re.findall(r"coop body scan angle=\S+ action=\d+ owner=-?\d+ leftpad=\S+ rightpad=\S+ yaw=\S+ owneryaw=\S+ weapon=(\d+)", host_text)
    assert scan and all(w == "0" for w in scan), f"the weapon stayed in the hand while the pad was out: {sorted(set(scan))}"
    after = host_text[host_text.rindex("coop body scan"):]
    assert re.search(r"coop body weapon type=1 ", after), "the weapon was not taken out again after the scan"
    print("ok    the other player's weapon is put away while it scans and taken out after")


def idle_live(temp):
    """The other player's body breathes with a weapon in its hands as it does without (docs/after-finishing/coop.md 12.21): its owner stands
    still for seconds, unarmed then with a pistol; the chest's and the head's places in the body's space move over that time as much
    armed as unarmed (the idle's clip, not one frame of it, under the weapon's arms)."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]

    def spread(text, action):
        # (how often the head and the chest moved more than a millimetre between two samples, 6 frames apart, in the idle's own action
        # once it has settled: a frozen idle holds the same pose sample after sample)
        rows = [[float(v) for v in (m[2] + "," + m[3]).split(",")]
                for m in re.finditer(r"coop body idle action=(\d+) weapon=\d+ chest=(\S+) head=(\S+)", text) if m[1] == action]
        rows = rows[len(rows) // 3:]
        assert len(rows) >= 20, f"too few idle samples of {action}: {len(rows)}"
        moved = sum(1 for a, b in zip(rows, rows[1:]) if max(abs(x - y) for x, y in zip(a, b)) > 0.001)
        return moved / (len(rows) - 1)

    def rate(text, action):
        # (the standing idle's clock against the game's: the samples are 6 frames of 1/60 s apart, the clock wraps at its span)
        rows = [(float(m[2]), float(m[3])) for m in re.finditer(r"coop body idle action=(\d+) weapon=\d+ chest=\S+ head=\S+ clock=(\S+) span=(\S+)", text)
                if m[1] == action]
        rows = rows[len(rows) // 3:]
        steps = sorted(((b[0] - a[0]) % a[1]) / 0.1 for a, b in zip(rows, rows[1:]) if a[1] > 0.0 and a[1] == b[1])
        assert len(steps) >= 20, f"too few idle clock samples of {action}: {len(steps)}"
        return steps[len(steps) // 2]

    host_text, _ = session(temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "900 ."],
                           [*place, "--start", "4,-5.4,55.5,90", "--input", "600 ."], 900)
    unarmed = spread(host_text, "283")
    unarmed_rate = rate(host_text, "283")
    host_text, _ = session(temp, "host", "guest", [*place, "--start", "-12.2,-14.278,60.92,180", "--input", "900 ."],
                           [*place, "--start", "4,-5.4,55.5,90", "--give", "WPN_HandGunBrowningMP_Entity", "--input", "600 ."], 900)
    armed = spread(host_text, "39")
    armed_rate = rate(host_text, "39")
    assert unarmed > 0.5, f"the unarmed idle does not move: {unarmed:.2f}"
    # the body's own standing idle plays at three quarters of its clip's speed, unarmed and under a weapon's arms (coop.md 12.22, T533)
    assert 0.7 < unarmed_rate < 0.8 and 0.7 < armed_rate < 0.8, f"the idle plays at {unarmed_rate:.2f} unarmed, {armed_rate:.2f} armed, not 0.75"
    assert armed > 0.8 * unarmed, f"the armed body stands still: its chest and head move in {armed:.0%} of the samples against {unarmed:.0%} unarmed"
    print(f"ok    the other player's body breathes with a weapon as without (chest and head move in {armed:.0%} of the samples armed, {unarmed:.0%} unarmed), "
          f"its idle at {unarmed_rate:.2f} of the clip's speed unarmed and {armed_rate:.2f} armed")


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
    # the reborn guest's body on the host wears what the guest's own puppet wears (colours and accessory too), and its family is one of the
    # two whose character kits the level loaded (a rebirth in a session takes one of them: the host has the clothes for it)
    pattern = r"family=\S+ outfit=\S+ shape=\S+ head=\S+ skin=\S+ body=\S+ acc=\S+ hat=\S+"
    own = re.findall(r"coop own look (%s)" % pattern, guest_text)
    shown = re.findall(r"coop body look applied for slot \d+ (%s)" % pattern, host_text)
    assert len(own) >= 2 and own[-1] == shown[-1], f"the reborn guest's look is not what the host shows of it: {own[-2:]} / {shown[-2:]}"
    families = {int(m[1]) for m in re.finditer(r"coop survivor of player \d(?: \(own\))?: entry=\d+ family=(\d+)", host_text)}
    assert int(re.match(r"family=(\d+)", own[-1])[1]) in families, f"the reborn guest is a family whose kit was not loaded: {own[-1]} / {families}"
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
                                    [*base, "--start", "-62.25,9.2,57.924,-90", "--input", "30 .;2 Q;250 .;2 Q;560 ."], 860)
    # (the guest stays to hear the host's door open: since the survivors' step, coop.md 12.19, both start their frames together)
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
    with tempfile.TemporaryDirectory(prefix="zd-coop-aim-") as temp:
        aim_arms(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-tags-") as temp:
        name_tags(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-") as temp:
        scanner_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-live-") as temp:
        scanner_live(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-gait-") as temp:
        gait(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-sounds-") as temp:
        player_sounds(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-shove-") as temp:
        shove_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-weapon-") as temp:
        scanner_weapon(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-kits-") as temp:
        survivors_kits(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-idle-") as temp:
        idle_live(Path(temp))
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
