#!/usr/bin/env python3
"""Co-op step C5: the host's world on the guest (docs/after-finishing/coop.md 12). It grows with the step's parts; now:

The guest pushes the Safe House subway's roaming zombie (the shove of `zombie_shove`): the paf the guest's player sends is
not applied on the guest (its zombies are the host's puppets) but goes to the host, which delivers it to its own zombie as
a hit of the guest's body; the zombie's reaction (its action) is the host's, and the guest shows it through the zombie
states. A host and a guest in the same place, each with its own save and config folders, over loopback.
Uses the installed game Data and temporary save/config folders; nothing enters the repo."""
import math
import os
import re
import sys
import tempfile
from pathlib import Path
from unittest.mock import patch

from check_coop_join import start_in, session
from check_coop_spike import DATA, finish, processes, wait_for

WOG = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
SHOVE_START = ["--start", "3.99,3.3,55.5,270", "--local-second", "4"]
# (the host stands a metre aside: its body on the guest is a body the guest's own would be pushed by)
HOST_SHOVE_START = ["--start", "5.4,3.3,55.5,270", "--local-second", "4"]


DOOR_LINE = re.compile(r"^\s*(\d+)\s+\S+ door (?:listed|moves|state) GPE_Door_WoodCardLocker\(\$DAD\)\.obj .*sight ([+-]?[\d.]+),([+-]?[\d.]+)",
                       re.M)


def own_rows(text):
    """A player's own rows (--every): (frame, feet x, feet y)."""
    return [(int(m[1]), float(m[2]), float(m[3])) for m in re.finditer(
        r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+\S+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+-?[\d.]+\s+-?[\d.]+\s+-?[\d.]+", text, re.M)]


def players_pass(temp):
    """Players do not collide with each other (docs/after-finishing/coop.md 12.24): the guest walks straight through the host, which
    stands still; the guest's way is not bent or stopped by the host's body, and the host is not pushed by the guest's; two players
    on one spot do not push each other apart (zombies still meet both, the bullets and blows still find the other body)."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    # (the line x -12.2 from y -11.5 is clear to -16.3 alone, with no zombie near; the host stands on it at -13.5)
    host_text, guest_text = session(temp, "host", "guest", [*wog, "--start", "-12.2,-13.5,60.92,90", "--every", "5", "--input", "400 ."],
                                    [*wog, "--start", "-12.2,-11.5,60.92,270", "--every", "5", "--input", "200 .;100 W;100 ."], 400)
    guest = [r for r in own_rows(guest_text) if r[0] >= 200]
    host = [r for r in own_rows(host_text) if r[0] >= 150]
    assert guest and host, "no rows"
    side = max(abs(x + 12.2) for _, x, _ in guest)
    assert guest[-1][2] < -15.0 and side < 0.1, f"the host's body stopped or turned the guest: it ended at {guest[-1][1:]}, {side:.2f} m off its line"
    moved = max(math.dist(host[0][1:], r[1:]) for r in host)
    assert moved < 0.05, f"the guest's body pushed the host {moved:.2f} m"
    print(f"ok    the guest walks through the host's body ({side:.3f} m off its line, to y {guest[-1][2]:.1f}), the host unmoved ({moved:.3f} m)")

    # two players on one spot stay where they are (they pushed each other apart, door_world's runs before T544)
    host_text, guest_text = session(temp, "host", "guest", [*wog, "--start", "-12.2,-13.5,60.92,90", "--every", "5", "--input", "400 ."],
                                    [*wog, "--start", "-12.2,-13.5,60.92,270", "--every", "5", "--input", "400 ."], 400)
    for name, text in (("host", host_text), ("guest", guest_text)):
        rows = [r for r in own_rows(text) if r[0] >= 100]
        assert rows, f"no rows of the {name}"
        moved = max(math.dist((-12.2, -13.5), r[1:]) for r in rows)
        assert moved < 0.05, f"the {name} was pushed {moved:.2f} m by the other player standing on its spot"
    print("ok    two players standing on one spot do not push each other")


def crouch_shown(temp):
    """The other player's body crouches as its owner does (docs/after-finishing/coop.md 12.24): the guest crouches into the Safe House
    subway's crouch area (regress.sh's player_crawl: E at the tunnel, the crawl through, the stand-up past it), the host watches from
    behind; the host's body of the guest goes down by its owner's hips curves (its head under the tunnel's 1.21 m ceiling, near the
    owner's 0.80 m eye), walks crouched, and stands up again."""
    wog = ["--wog", "M01M02_SafeHouseRoomToSUB"]
    host_text, guest_text = session(temp, "host", "guest", [*wog, "--start", "-6.6,18.268,55.6,0", "--input", "650 ."],
                                    [*wog, "--start", "-5.2,18.268,55.6,0", "--every", "10", "--give", "WPN_HandGunBrowningMP_Entity",
                                     "--input", "30 .;2 E;120 .;60 W;120 .;100 W;218 ."], 650)
    eyes = [float(m[1]) for m in re.finditer(r"^\s*\d+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+(\S+)", guest_text, re.M)]
    assert eyes and min(eyes) < 0.85, f"the guest did not crouch (its eye at least {min(eyes, default=0):.2f} m over its feet)"
    rows = [(float(m[2]), float(m[3]), m[1]) for m in re.finditer(r"coop body idle action=\S+ weapon=(\S+) chest=\S+ head=[^,]+,[^,]+,(\S+) clock=\S+ span=\S+ crouch=(\S+)", host_text)]
    body = [(head, crouch) for head, crouch, _ in rows]
    assert body, "the host traced no body of the guest"
    down = [head for head, crouch in body if crouch >= 0.99]
    assert down, f"the guest's body never crouched fully: {[c for _, c in body][:40]}"
    assert max(down) < 1.1, f"the crouched body's head is {max(down):.2f} m up, over the tunnel's 1.21 m ceiling with the skull"
    standing = [head for head, crouch in body if crouch == 0.0]
    assert standing and min(standing[:3]) > 1.45 and body[-1][1] == 0.0 and body[-1][0] > 1.45, \
        f"the body did not stand before and after: first {body[:3]}, last {body[-1]}"
    print(f"ok    the guest's body crouches with its owner (its head {min(down):.2f} to {max(down):.2f} m up crouched, {body[-1][0]:.2f} standing again)")
    # its pistol put away in the crouch area as its first person's is, and taken out again past it (coop.md 12.62)
    # (the area's exit raises it as the body starts to stand: its last crouched samples may hold it again)
    weapons = [weapon for _, crouch, weapon in rows if crouch >= 0.99][:-3]
    assert weapons and all(w in ("0", "-1") for w in weapons), f"the crouched body still holds its weapon: {sorted(set(weapons))}"
    before = [weapon for _, crouch, weapon in rows[:next(i for i, r in enumerate(rows) if r[1] > 0.0)]]
    assert any(w not in ("0", "-1") for w in before) and rows[-1][2] not in ("0", "-1"), \
        f"the body's weapon was not out before and after the crawl: {before}, {rows[-1][2]}"
    print("ok    the guest's weapon is put away on its body in the crouch area and out again past it")


def chute_all(temp):
    """The Nightmare's chute takes every player (docs/after-finishing/coop.md 12.24): whichever player steps into LD_entre_teleport (the host
    by a teleport, then the guest), the host's CineEVT_RTC_MNm__M01_Nightmare_Fall starts and is named to the guest; the player who was
    not in it is put where the other stood, and both fall down the shaft to Cine_Teleport_out (-2.49, -25.75, -29.64), each on its own
    machine. Before T547 the guest stayed at the top whichever went in, and fell with neither (its event's cues never ran on it)."""
    wog = ["--wog", "M00_Nightmare", "--opening", "--every", "20"]
    enter = ["--teleport", "1,-2.81,-25.82,0.7,180"]
    for who in ("host", "guest"):
        host_text, guest_text = session(temp, "host", "guest",
                                        [*wog, "--start", "0.6,-25.85,2.93,175", *(enter if who == "host" else []), "--input", "500 ."],
                                        [*wog, "--start", "1.6,-25.85,2.93,175", *(enter if who == "guest" else []), "--input", "500 ."], 500)
        for name, text in (("host", host_text), ("guest", guest_text)):
            rows = [(f, x, y, z) for f, x, y, z in (
                (int(m[1]), float(m[2]), float(m[3]), float(m[4])) for m in re.finditer(
                    r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+\S+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s", text, re.M))]
            assert rows, f"no rows of the {name}"
            end = rows[-1]
            assert end[3] < -29.0 and math.dist(end[1:3], (-2.49, -25.75)) < 1.5, \
                f"the {who} went in, but the {name} did not reach the shaft's bottom: it ended at {end[1:]}"
        print(f"ok    the {who} steps into the chute and both players fall to its bottom")


def door_world(temp):
    """The host opens a card door (it has the card, `check_door_attachments.py`'s door); the guest stands still: the door's
    places on the host reach the guest's object, which shows the host's open door although its own door never opened."""
    # (the guest 1.5 m behind the host: a body stands where its owner is, coop.md 12.23, and two that start in one place push each other)
    wog = ["--wog", "M01M02_SafeHouseRoomSASS"]
    host_text, guest_text = session(temp, "host", "guest", [*wog, "--start", "-36.5,-15.535,60.941,0", "--give-item", "523,1", "--every",
                                                             "20", "--doors", "--input", "30 .;2 E;300 ."],
                                    [*wog, "--start", "-38,-15.535,60.941,0", "--every", "20", "--doors", "--input", "332 ."], 332)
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


def zombie_switch(temp):
    """A zombie switches between the players by their distance now (docs/after-finishing/coop.md 12.23): two zombies first go for
    the guest; the host walks up to one of them and it leaves the guest for the host (the guest still detected and more than the
    2 m margin farther), then the host backs away. Every switch between two detected players takes one nearer by the margin."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, _ = session(temp, "host", "guest",
                           [*wog, "--start", "-2,-8,55.5,40", "--zombies", "--zombie", "Roaming_00", "--omniscient", "Roaming_00",
                            "--every", "40", "--input", "60 .;200 W;20 .;400 S+LShift;300 ."],
                           [*wog, "--start", "7,-7,55.5,-90", "--input", "2400 ."], 980)
    rows = [(m[1], int(m[2]), float(m[3]), float(m[4])) for m in re.finditer(
        r"coop zombie (\S+) at \S+ targets player (\d) at (\S+) m, the one before at (\S+) m", host_text)]
    assert rows, "no zombie chose a player"
    first = {}
    for zombie, player, _, _ in rows:
        first.setdefault(zombie, player)
    assert 1 in first.values(), f"no zombie went for the guest first: {rows}"
    live = [r for r in rows if r[3] >= 0]
    assert any(r[1] == 0 for r in live), f"no zombie left the guest for the nearer host: {rows}"
    bad = [r for r in live if not r[2] + 2.0 <= r[3] + 1e-3]
    assert not bad, f"a zombie switched to a player that was not nearer by the margin: {bad}"
    back = any(r[1] == 1 for r in rows[2:])
    print(f"ok    a zombie leaves the guest for the host who comes nearer, by the margin ({'and back to the guest' if back else 'no switch back this run'})")


def finish_offered(temp, give):
    """One session of finish_guest's (the host knocks the zombie down, the guest walks up and holds the left mouse), up to four
    until the guest is offered the blow; the host's and the guest's texts."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    # (where the zombie lands, and so whether the guest is offered the blow, varies with the session's timing; the guest is offered
    # it in about two runs of three: up to four sessions until it is, the rest checked strictly)
    for attempt in range(4):
        folder = Path(temp) / f"attempt{attempt}"  # (a fresh save and config each time)
        folder.mkdir()
        host_text, guest_text = session(
            folder, "host", "guest",
            [*wog, "--start", "3.99,3.3,55.5,270", "--local-second", "4", "--zombie", "Roaming_00", "--zpaf", "0x100032,95,6,6,3,2.5,3",
             "--melee", "--every", "60", "--input", "1400 ."],
            # (the combo as zombie_finish's, three pafs by frame 480 that lay the zombie down at 4.0,-1.7 from frame 493 to 603;
            # zombie_finish_lying's four only staggered it here, the blow offered when its fall happened to go one way. The guest waits
            # off the zombie's way, never 2 m nearer it than the host (a zombie takes the nearest detected player since T534, and
            # turned to it, or met by a walking guest, the pafs knock it another way), and walks up once it is down, to where
            # zombie_finish's player is offered the blow, on the side the zombie faced)
            [*wog, "--start", "2.5,1.0,55.5,319", *give, "--melee", "--interact", "--every", "60", "--input",
             "495 .;50 W;5 .;" + "30 LMB;10 .;" * 12 + "370 ."], 1400)
        if re.search(r"interact prompt .* beh \[[^]]*53", guest_text):
            break
    assert re.search(r"interact prompt .* beh \[[^]]*53", guest_text), "the guest was never offered (or never started) the finishing blow"
    return host_text, guest_text


def finishing_feet(host_text):
    """The host's body of the guest while its finishing blow plays whole (coop.md 12.72): its feet's heights over the ground."""
    feet = [(float(a), float(b)) for a, b in re.findall(r"coop body finishing action=\d+ feet=(\S+),(\S+) head=", host_text)]
    assert feet, "the host's body of the guest never played the finishing blow whole (its IK and stride off)"
    assert min(min(f) for f in feet) >= -0.02, f"a foot of the guest's body went under the ground in the blow: {min(min(f) for f in feet)}"
    return feet


def finish_guest(temp):
    """A guest's finishing blow (docs/after-finishing/coop.md 12.23): the host knocks a zombie down (the combo's three pafs, as
    zombie_finish); the guest's copy is lying too (the host's puppet category comes with its state, and the offer reads it), the
    guest walks up with a bat and holds the left mouse: its finishing blow (0x53) starts, the begin and the end go to the host, whose
    zombie freezes (and plays its own blow when its category has one) and dies. The host's body of the guest plays the bat's blow
    whole, its feet on the ground (coop.md 12.72)."""
    host_text, guest_text = finish_offered(temp, ["--give", "WPN_BaseballBat_Entity"])
    sent = re.findall(r"coop guest finish sent key=(\w+) (begin|end)", guest_text)
    assert [w for _, w in sent] == ["begin", "end"], f"the guest did not send the blow's begin and end: {sent}"
    got = re.findall(r"coop host finish from=1 key=(\w+) (begin|end) alive=(\d) taken=(\d)", host_text)
    assert [(k, w) for k, w, _, _ in got] == sent and all(a == "1" and t == "1" for _, _, a, t in got), f"the host did not take them: {got}"
    # (its own blow, 0x3E, only when its category has the action: not while the knock-down's fall still plays, as in a single game)
    after = host_text[host_text.index("coop host finish from=1"):]
    rows = re.findall(r"zombie LD_Spawner_Scripted_Roaming_00\.obj act \S+ node \S+ cat \d+ beh \[([^]]*)\] brain \S+ hp (\S+)", after)
    assert any("59" in b for b, _ in rows), "the host's zombie was not frozen for the blow"
    assert rows and float(rows[-1][1]) == 0.0, f"the host's zombie is not dead after the blow: {rows[-1] if rows else None}"
    feet = finishing_feet(host_text)
    assert max(max(f) for f in feet) < 0.2, f"the bat's blow lifted a foot of the guest's body: {max(max(f) for f in feet)}"
    print("ok    a guest's finishing blow on a downed zombie: offered on the guest, begun and ended on the host, which kills it")
    print("ok    the host's body of the guest plays the bat's blow whole, both feet on the ground")


def finish_stomp(temp):
    """A guest's finishing blow without the bat (its default SA80, drawn or not as the session's start gives it): the first person's
    stomp on the head (the merged weapon kit's action, or with empty hands the first person's own, merged into the body's kit), shown whole on the host's body of the guest (coop.md 12.72): no leg IK pinning the stomping foot, no stride, no
    look; the body set on its lower foot, so the stomping foot rises and comes down and neither goes under the ground."""
    host_text, _ = finish_offered(temp, [])
    feet = finishing_feet(host_text)
    assert max(max(f) for f in feet) > 0.4, f"the stomp never lifted a foot of the guest's body: {max(max(f) for f in feet)}"
    print("ok    the host's body of the guest stomps whole: a foot rises over 0.4 m, none under the ground")


def passage_grabs(temp):
    """Either player enters first. Both machines must play both halves of the ambush and release the victim."""
    for place, world, entry, behind, zombie, victim, attacker in [
        ("tower", "M10_TowerBeachtoTowerCastleInterior", "-211.809,-66.940,-20,91.1", "-211.809,-69.94,-20,91.1",
         "LD_SPW_SleeperTraitor_002_Grab", 400, 573),
        ("palace", "M06_PalaceSAS1toPalace", "-321.543,-12.556,6,89.6", "-321.543,-12.906,6,89.6",
         "SPW_Zombie_Chambre01", 405, 637),
    ]:
        base = ["--wog", world, "--every", "6", "--zombie", zombie, "--interact", "--anim", "--melee"]
        for lead in (0, 1):
            name = place + ("guest" if lead else "host")
            args = [[*base, "--start", entry if i == lead else behind,
                     "--input", "180 .;2 E;300 W;260 ." if i == lead else "742 ."] for i in (0, 1)]
            logs = session(temp, name + "h", name + "g", *args, 742)
            own = re.findall(r"coop own grab action=(-?\d+)", logs[lead])
            shown = re.findall(r"coop body grab action=(\d+) has=1", logs[1 - lead])
            stages = [str(victim + i) for i in range(3)]
            assert own[-4:] == stages + ["-1"] and shown[:3] == stages, (name, own, shown)
            for side, log in enumerate(logs):
                actions = re.findall(rf"zombie {zombie}\.obj st .*? act (-?\d+) node", log)
                assert all(str(attacker + i) in actions for i in range(3)), (name, side, actions)
            # Compare the local victim and attacker during the middle of the
            # struggle against the host-led run. Correct clip IDs alone can
            # still leave the two actors metres apart.
            import math
            player_xy = {int(f): (float(x), float(y)) for f, x, y in re.findall(
                r"^ *(\d+) +[\d.]+ +\d+ +\d+ +[-\d.]+ +([-\d.]+) +([-\d.]+) ", logs[lead], re.M)}
            pairs = [(*player_xy[int(f)], float(x), float(y)) for f, x, y in re.findall(
                rf"^ *(\d+) +[\d.]+ zombie {zombie}\.obj st \S+ at ([^,]+),([^,]+),\S+ sight \S+ act {attacker + 1} ",
                logs[lead], re.M) if int(f) in player_xy]
            assert pairs, name
            middle = pairs[len(pairs) // 2]
            if not lead:
                reference = middle
            else:
                assert math.dist(reference, middle) < 0.35, (name, reference, middle)
            # The victim's action starts immediately. A buffered zombie used to
            # run several frames behind it even on localhost.
            for phase in range(attacker, attacker + 3):
                first = re.search(rf"coop shown zombie key=\w+ now=\d+ at=(\S+) latest=(\d+) .*? action={phase}\n", logs[1])
                assert first and float(first[1]) >= int(first[2]), (name, phase, first)
            print(f"ok    {name} both players see the victim and the attacking zombie through the grab")


def crawler_grab_guest(temp):
    """A crawler's grab of the guest (coop.md 12.72): the guest stands where crawlg's player did and the host's crawler (the shin
    hit's) comes for it. The guest's body carries its owner's health, so the punch curve lets the crawler grab after a few punches; the
    host's grab of the body tells each step to the guest, whose player is held in it (the paired actions, partnerless) and sees the
    counter's prompt. Without a press: the struggle lost, the lethal bite in the third person, the guest dead. Pressing through the
    window: the counter goes to the host, the zombie is thrown off, the guest lives. The host's body of the guest shows each step."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]

    def grabbed(name, guest_input):
        folder = Path(temp) / name
        folder.mkdir()
        return session(folder, "host", "guest",
                       [*wog, "--start", "0.5,9.0,55.5,-90", "--local-second", "1", "--every", "15", "--zombie", "Roaming_00",
                        "--input", "2400 ."],
                       [*wog, "--start", "3.99,5,55.5,-90", "--give-item", "507,1,1", "--zpaf", "0x100,150,1,1,2,0.5,1",
                        "--local-second", "1", "--every", "15", "--melee", "--drc", "--hud", "--anim", "--input", guest_input], 2400)

    def steps(host_text, guest_text):
        sent = [int(g, 16) for g in re.findall(r"coop host grab step to=1 zombie=\w+ generic=([0-9A-F]+) ", host_text)]
        got = [int(g, 16) for g in re.findall(r"coop guest grab step zombie=\w+ generic=([0-9A-F]+) .* found=1", guest_text)]
        assert sent and got == sent, f"the guest did not get the host's grab steps: {sent} / {got}"
        shown = [int(a) for a in re.findall(r"coop body grab action=(-?\d+) has=1", host_text)]
        return sent, shown

    host_text, guest_text = grabbed("lost", "2400 .")
    sent, shown = steps(host_text, guest_text)
    assert sent[:4] == [0x200005, 0x200019, 0x200017, 0x20000E], f"not the crawler's grab, struggle, lost and lethal bite: {sent}"
    assert 'displayActiveText2Event("1", "COUNTER"' in guest_text, "the guest was never shown the counter's prompt"
    assert re.search(r"coop guest bite from zombie=\w+ damage=\S+ lethal=1 health=0\.00", guest_text), "the guest was not bitten to death"
    assert 'coop chat "Guest died"' in host_text, "the host did not see the guest die"
    assert shown[:2] == [251, 255] and "coop body third-person action=242" in host_text, \
        f"the host's body of the guest did not show the struggle, the lost one and the bite: {shown}"
    print("ok    a crawler grabs the guest: held on the guest, the struggle's prompt, lost, bitten to death; the host's body shows it")

    presses = "600 ." + ";1 LMB;9 ." * 90 + ";900 ."
    host_text, guest_text = grabbed("counter", presses)
    sent, shown = steps(host_text, guest_text)
    assert sent[:3] == [0x200005, 0x200019, 0x200015], f"not the crawler's grab, struggle and throw-off: {sent}"
    assert "coop guest grab counter sent" in guest_text and re.search(r"coop host grab counter from=1 zombie=\w+ taken=1", host_text), \
        "the guest's counter did not reach the host's grab"
    # (only the first grab's outcome, to its release: another zombie of the subway may grab the guest later, once the presses are over)
    def first_grab(text, release):
        found = re.search(release, text)
        return text[:found.end()] if found else text
    guest_first = first_grab(guest_text, r"coop guest grab step zombie=\w+ generic=FFFFFFFF done=1 ")
    host_first = first_grab(host_text, r"coop host grab step to=1 zombie=\w+ generic=FFFFFFFF done=1 ")
    assert "coop guest bite from" not in guest_first and 'coop chat "Guest died"' not in host_first, "the guest died after its counter"
    assert shown[:2] == [251, 253], f"the host's body of the guest did not show the struggle and the throw-off: {shown}"
    print("ok    the guest's counter in the struggle reaches the host: the crawler is thrown off and the guest lives")


def reload_cancel(temp):
    """Sprint out of magazine reloads on both peers. Empty cancel slots must release the arms."""
    place = ["--wog", WOG]
    script = ["--input", "150 .;3 R;18 .;45 W+LShift;175 ."]
    host, guest = session(temp, "host", "guest",
                          [*place, "--start", "7,-7,55.5,-90", "--give", "WPN_HandGunBrowningMP_Entity,2,20", *script],
                          [*place, "--start", "4,-5.4,55.5,90", "--give", "WPN_UMP45_Entity,3,60", *script], 391)
    for log, gun in ((host, 11), (guest, 1)):
        before, cancel, after = log.partition("coop body reload cancel action=")
        assert cancel and f"coop body idle action=34 weapon={gun} " in before, f"missing reload or cancel for {gun}"
        # Pose samples are six frames apart. Allow one in-flight sample at the event boundary.
        actions = re.findall(rf"coop body idle action=(\d+) weapon={gun} ", after)
        assert "39" in actions[:2] and "34" not in actions[1:], f"arms kept reloading for {gun}: {actions[:8]}"
    print("ok    both peers return to weapon idle when sprint cancels a magazine reload")


def shotgun_reload(temp):
    """The pump shotgun's reload shown shell by shell (docs/after-finishing/coop.md 12.23): the guest fires it twice and reloads; its
    owner's reload goes a round at a time (PlayableActor::reloadRoundEnded, 0x100E5F50: 35 a shell, 36 the end); the host's body of it
    plays each shell it put in and the end, not the reload's start alone."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--start", "7,-7,55.5,-90", "--input", "900 ."],
                                    [*place, "--start", "4,-5.4,55.5,90", "--give", "WPN_ShotGun01_Entity,4,9", "--input",
                                     "150 .;10 RMB;5 RMB+LMB;60 RMB;5 RMB+LMB;60 RMB;30 .;3 R;500 ."], 900)
    recoil = [float(v) for v in re.findall(r"coop body stride .* recoil=([0-9.]+)", host_text)]
    kicks = sum(a < 1.0 <= b for a, b in zip(recoil, recoil[1:]))
    assert kicks == 2 and recoil[-1] == 0, f"expected two separate kicks and recovery, got {recoil}"
    rounds = re.findall(r"coop body reload round action=(\d+) end=(\d)", host_text)
    shells = [a for a, e in rounds if e == "0"]
    assert len(shells) >= 2, f"the body did not put the shells in one by one: {rounds}"
    assert rounds and rounds[-1][1] == "1", f"the body did not end the reload: {rounds}"
    # A gap between shell events used to put the gun back at the chest (weapon wait 39).
    start = host_text.index("coop body reload round action=")
    end = host_text.index(f"coop body reload round action={rounds[-1][0]} end=1", start)
    inserts = host_text[start:end]
    assert "coop body idle action=39 weapon=2 " not in inserts, "pump shotgun returned to idle between shells"
    print(f"ok    the pump shotgun's reload is shown shell by shell ({len(shells)} shells) and ended on the other machine")


def benelli_reload(temp):
    """Check trigger hand clearance throughout both aimed and idle Benelli reloads."""
    place = ["--wog", WOG, "--give", "WPN_BenelliM4_Entity,2,20"]
    host, guest = session(temp, "host", "guest",
                          [*place, "--start", "7,-7,55.5,-90", "--input", "130 .;4 R;450 ."],
                          [*place, "--start", "4,-5.4,55.5,90", "--input", "130 .;40 RMB;4 RMB+R;120 RMB;250 ."], 584)
    for log, opening in ((host, "64"), (guest, "34")):
        rows = re.findall(r"body Benelli reload action=(\d+) depth=([-\d.]+)", log)
        for action in (opening, "35", "36"):
            depths = [float(depth) for a, depth in rows if a == action]
            assert depths and min(depths) >= 0.23, f"Benelli hand too close or missing for {action}: {depths}"
        actions = [a for a, _ in rows]
        assert "39" not in actions[actions.index(opening):actions.index("36")], "idle between Benelli shells"
    print("ok    Benelli reload clearance from idle and aim")


def double_barrel_reload(temp):
    """After one shot the host needs one shell and the guest needs both."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    fire = ["--input", "120 .;60 RMB;3 RMB+LMB;130 RMB;25 .;4 R;310 ."]
    host, guest = session(temp, "host", "guest",
                          [*place, "--start", "7,-7,55.5,-90", "--give", "WPN_HunterShotGun_Entity,2,20", *fire],
                          [*place, "--start", "4,-5.4,55.5,90", "--give", "WPN_HunterShotGun_Entity,1,20", *fire], 660)
    for log, expected in ((host, [0, 1, 2, 3]), (guest, [0, 1, 3])):
        masks = re.findall(r"coop shell visuals=(\d+) firstPerson=(\d+)", log)
        assert masks and masks[-1] == ("4", "0"), f"remote shells need world depth: {masks}"
        stages = [int(value) for value in re.findall(r"coop double-barrel stage=(\d+)", log)]
        assert stages == expected, f"double-barrel stages {stages}, expected {expected}"
    print("ok    double-barrel opens, inserts one or two shells and closes on the other machine")


def ladder_shown(temp):
    """Climb the supermarket ladder with a bat, pausing on the way up."""
    place = ["--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--profile", "rebirth",
             "--give", "WPN_BaseballBat_Entity", "--melee", "--every", "2"]
    for name, start, script, frames, steps in (
        ("up", "-29.03,106.65,0.08,0", "130 .;3 E;110 .;80 W;50 .;250 W;100 .", 723, (311, 312)),
        ("down", "-27.2,106.665,4.05,180", "130 .;3 E;210 .;320 S;110 .", 773, (313, 314)),
    ):
        host, guest = session(temp, name, "g" + name, [*place, "--start", start, "--input", script],
                              [*place, "--start", "-31,106.65,0.08,0", "--input", f"{frames} ."], frames)
        assert "coop own third-person action=-4" in host, "missing ladder weapon lowering"
        own = re.findall(r"coop own third-person action=(3[12]\d)", host)
        seen = re.findall(r"coop body third-person action=(3[12]\d)", guest)
        assert seen == own and len(seen) >= 4, (own, seen)
        climb, _, after = guest.partition("coop body third-person action=" + seen[-1])
        assert "coop body weapon type=6 action=30" in after, "missing redraw"
        assert set(re.findall(r"coop body third-person facing=.*? weapon=(\d+)", climb)) == {"0"}
        for step in steps:
            rows = re.findall(rf"body ladder action={step} phase=([\d.]+) gazeZ=([-\d.]+) feet=([\d.,-]+)", guest)
            gaps = [float(feet.split(",")[1]) - float(feet.split(",")[3]) for _, _, feet in rows]
            assert gaps and min(gaps) < -0.18 and max(gaps) > 0.18, f"feet did not alternate on {step}"
            if name == "up":
                assert min(float(z) for _, z, _ in rows) > 0.2, f"head looking down on {step}"
        if name == "up":
            held = re.findall(r"body ladder action=312 phase=1.000 gazeZ=[-\d.]+ feet=([\d.,-]+)", guest)
            assert len(held) > 10 and len(set(held[-10:])) == 1, "unstable pose on the rung"
    print("ok    ladder steps, pause, weapon lowering and redraw")


def vault_shown(temp):
    """Vault the Safe House wall with a bat. Track the visible head in world space
    so the late rise of the movement box cannot hide in a relative bone trace."""
    place = ["--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give", "WPN_BaseballBat_Entity"]
    host, guest = session(temp, "host", "guest",
                          [*place, "--start", "-58.6,-2.37,57.913,0", "--input", "140 .;3 E;250 ."],
                          [*place, "--start", "-61,-1.4,57.913,0", "--input", "393 ."], 393)
    assert re.search(r"coop own third-person action=-3.*coop own third-person action=232", host, re.S), \
        "weapon lowering was not sent before the vault"
    _, vault, after = guest.partition("coop body third-person action=232")
    assert vault and "coop body weapon type=6 action=30" in after, "bat was not drawn after vaulting"
    assert set(re.findall(r"coop body third-person facing=.*? weapon=(\d+)", after)) == {"0"}, \
        "weapon visible during vault"
    height = []
    z = None
    for line in guest.splitlines():
        if "coop shown body slot=1 " in line:
            z = float(line.split(" z=")[1].split()[0])
        if "coop body vault action=232 " in line and z is not None:
            height.append(z - 57.913 + float(line.split("head=")[1]))
    assert len(height) > 50 and 1.8 < max(height) < 2.4, f"unexpected head arc: {height}"
    assert max(height[-10:]) < 1.9, f"late rise at landing: {height[-10:]}"
    print(f"ok    weapon lowered and drawn around vault, head peaks at {max(height):.2f} m")


def bar_shown(temp):
    """An action of the third person shown in place (docs/after-finishing/coop.md 12.23): the guest, a pistol in hand, removes the
    subway door's bar (player_door_bar: teleported to the bar's waypoint, facing the door, 0x1000038 in the third person, the mashing);
    the host's body of it plays the action turned as its owner is (not by the look's steering) and with no weapon in its hands; the bar is
    off on the host too and the host opens the door from the bar's side."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    mash = "1 E;3 .;" * 14
    host_text, guest_text = session(
        temp, "host", "guest",
        [*wog, "--start", "-0.3,13.3,55.46,-90", "--doors", "--interact", "--every", "60", "--input", "700 .;2 E;200 .;2 E;200 ."],
        [*wog, "--start", "0.9,13.4,55.46,-90", "--give", "WPN_HandGunBrowningMP_Entity", "--doors", "--interact", "--drc", "--every",
         "60", "--input", "60 .;2 E;150 .;" + mash + "800 ."], 1100)
    rows = [(float(a), float(b), int(w)) for a, b, w in re.findall(r"coop body third-person facing=(\S+) owner=(\S+) weapon=(-?\d+)", host_text)]
    assert len(rows) > 10, f"the bar's action was not shown on the body ({len(rows)} rows)"
    import math
    off = [abs(math.remainder(a - b, 2 * math.pi)) for a, b, _ in rows[2:]]
    assert max(off) < 0.05, f"the body is not turned as its owner during the action: {max(off):.2f} rad"
    assert all(w == 0 for _, _, w in rows[2:]), f"the weapon stayed in the hands during the action: {sorted({w for *_, w in rows})}"
    bar = re.findall(r"door lock GPE_Door_MetalClassicBlue\.obj 2 type 6 active \d on (\d)", host_text)
    assert bar and bar[-1] == "0", "the bar is still on the host's door"
    opened = re.findall(r"door moves GPE_Door_MetalClassicBlue\.obj state (\d+)", host_text)
    assert "10" in opened, "the host could not open the door the guest unbarred"
    assert "coop body mash" not in host_text, "the guest's button taps reached the host"
    assert "item=101 rank=0" in host_text and "item=8 rank=1" in host_text, "missing bar or effort sound"
    print("ok    the bar's removal is shown in place (turned as its owner, no weapon) and the door it unbarred opens for the other player")


def plank_audio(temp):
    """Only the guest hears the prompt. Both hear the planks and survivor."""
    place = ["--wog", "M01M02_SafeHouseRoomSASS", "--sound"]
    host, guest = session(
        temp, "host", "guest", place,
        [*place, "--give-item", "511,1", "--teleport", "0.5,-47.6,-11.08,57.932,0",
         "--input", "60 .;6 Q;150 .;" + "1 E;3 .;" * 14 + "300 .", "--interact", "--drc"], 700)
    for trace in (host, guest):
        assert "Door_Brcd_Cy" in trace and "Door_Brcd_Up" in trace, "missing plank audio"
        assert "ONO_EFF_GEN_HARD" in trace, "missing survivor effort"
    assert "HUD_DRC_AppMashing_PointGen_Up" in guest and "HUD_DRC_AppMashing_PointGen_Up" not in host
    print("ok    plank removal and effort sounds shared, button feedback local")


def deep_water_shown(temp):
    """Deep water shown on the other machine (docs/after-finishing/coop.md 12.23): the guest, a pistol in hand, walks into the front swamp's
    deep water (behaviour 0x58) and out again; the host's body of it puts the pistol away, plays the bag's take-out, holds the bag over its
    head still and walking (121 and 122) with the body's backpack on RightProp1, puts it back (123) and takes the pistol out again."""
    wog = ["--wog", "M04M05_FrontSwamptoFrontGates"]
    host_text, guest_text = session(
        temp, "host", "guest", [*wog, "--start", "-126,-31,-5,0", "--input", "900 ."],
        [*wog, "--start", "-126,-28,-5,0", "--give", "WPN_HandGunBrowningMP_Entity", "--input", "240 .;50 S;310 W;300 ."], 900)
    rows = [(int(a), int(b), float(c), int(w)) for a, b, c, w in
            re.findall(r"coop body deep water state=(\d) action=(\d+) has=1 bag=\d above=(\S+) weapon=(\d+)", host_text)]
    assert rows, "the guest's deep water was not shown on its body"
    lifts = re.findall(r"coop bag shoulder arm=(\d) lift=(\S+) rise=(\S+)", host_text)
    assert {arm for arm, lift, rise in lifts if float(lift) > 0.9 and float(rise) > 0} == {"0", "1"}, \
        "both clavicles must rise during the overhead carry"
    assert re.search(r"coop body water contact=1 ripple=1.*?coop body water contact=0 ripple=0", host_text, re.S), \
        "the remote puppet never entered and left the water effect zone"
    before = host_text.split("coop body deep water", 1)[0]
    assert "coop body weapon type=1 action=49 " in before, "pistol vanished without lowering before the bag lift"
    flags = [(int(f) & 32, int(w)) for f, w in re.findall(r"coop own flags=(\d+) weapon=(\d+)", guest_text)]
    raised = flags.index((32, 0))
    assert (0, 0) in flags[raised:flags.index((0, 1), raised)], "bag lowering was delayed until weapon draw"
    actions = {a for _, a, _, _ in rows}
    assert {120, 121, 122, 123} <= actions, f"the bag's actions were not all played: {sorted(actions)}"
    held = [c for s, a, c, _ in rows if s == 2 and a in (121, 122)]
    assert held and min(held) > 0.15, f"the bag is not held over the head: {held[:4]}"
    assert all(w == 0 for *_, w in rows), "the weapon stayed in the hand in deep water"
    assert rows[-1][0] == 0, "the bag was not put away after the water"
    after = host_text[host_text.rindex("coop body deep water"):]
    assert re.search(r"coop body weapon type=1 ", after), "the weapon was not taken out again after the water"
    print("ok    deep water is shown on the other player's body: the weapon away, the bag over its head, put back and the weapon out again")


def jammer_shown(temp):
    """The radar jammer (the nurse) on the guest's screen (docs/after-finishing/coop.md 12.23): 400 damage on the host makes her teleport;
    the guest's replica of her vanishes (unrendered) with the ghost running off, hears her whispers and reappears (rendered, the ghost
    gone). Then 2,000 damage kills her: the guest's replica reads her animation's signals, so her death's voice and the final
    disappearance (with its exploding effect) play there too, and the zombies' sounds reach the guest at least half as often as the host."""
    wog = ["--wog", "M15_PalacetoPalaceSAS1"]
    nurse = ["--zombie", "SPW_Zombie_Nurse.obj", "--omniscient", "SPW_Zombie_Nurse.obj"]
    (temp / "teleport").mkdir()
    host_text, guest_text = session(
        temp / "teleport", "host", "guest",
        [*wog, "--start", "-302.6,103.5,9.5,90", *nurse, "--zpaf", "0x100,400,1,0,1.0,10,1", "--every", "60", "--input", "1100 ."],
        [*wog, "--start", "-301.6,103.5,9.5,90", "--every", "60", "--input", "1100 ."], 1100)
    sent = re.findall(r"coop host jammer key=\w+ event=(\d)", host_text)
    shown = [(int(e), int(r), int(g)) for e, r, g in re.findall(r"coop guest jammer key=\w+ event=(\d) point=-?\d+ rendered=(\d) ghost=(\d)", guest_text)]
    assert "1" in sent and "3" in sent, f"the host's nurse did not teleport: {sent}"
    assert (1, 0, 1) in shown, f"the guest's nurse did not vanish with her ghost: {shown[:3]}"
    assert any(e == 2 for e, _, _ in shown), "the guest heard none of her whispers"
    assert shown[-1] == (3, 1, 0), f"the guest's nurse did not reappear: {shown[-1:]}"
    (temp / "death").mkdir()
    host_text, guest_text = session(
        temp / "death", "host", "guest",
        [*wog, "--start", "-302.6,103.5,9.5,90", *nurse, "--zpaf", "0x100,2000,1,0,1.0,10,1", "--every", "60", "--sound", "--input", "1100 ."],
        [*wog, "--start", "-301.6,103.5,9.5,90", "--every", "60", "--sound", "--input", "1100 ."], 1100)
    for name in ("ZMB_ACT_PRN_BoohDeath_Nurse_N1", "Zmb_Nrs_N1_Sfx_Teleport_FinalDisappear"):
        assert name in host_text and name in guest_text, f"{name} did not play on both machines"
    count = lambda text: len(re.findall(r"\b(?:Zmb|ZMB)_\w+\.set", text))
    assert count(guest_text) * 2 >= count(host_text), f"the guest hears few of the zombies' sounds: {count(guest_text)} of {count(host_text)}"
    print("ok    the radar jammer vanishes, whispers and reappears on the guest, and her death and the zombies' sounds play there")


def radio_jammer(temp):
    """Shoot the rotating head, then probe its collision on both machines."""
    common = ["--wog", "M11_GasStationSAS1toGasStation", "--give", "WPN_HandGunBrowningMP_Entity,3,0",
              "--drc-level", "2,10", "--give-item", "520,1", "--give-item", "532,1", "--sound", "--bullets",
              "--ray-eye", "119,5", "--ray", "260,-158.4,97.16,-1.05,-4,0,0", "--every", "60"]
    shoot = common + ["--start", "-158,97.16,-2.1,180", "--input", "60 .;1 . 0,115;60 RMB;2 RMB+LMB;180 ."]
    watch = common + ["--start", "-158,98.66,-2.1,180", "--input", "333 ."]
    for owner, host, guest in (("guest", watch, shoot), ("host", shoot, watch)):
        h, g = session(temp, owner + "-host", owner + "-guest", host, guest, 333)
        assert "GPE_Jammer_Up.obj" in (g if owner == "guest" else h)
        for log in (h, g):
            assert log.count("GPE_RadarJammer_Explo.set") == 1
            assert log.index("MiniMap_Sonar_Static_02_Start.set") < log.index("MiniMap_Sonar_Static_Stop.set")
            assert re.search(r"260 +4.333 ray from .*: hit 0, 0 hits", log)
    print("ok    either player can destroy the Gas Station jammer and clear both radars")


def explosion_shared(temp):
    """Explosives on both machines (docs/after-finishing/coop.md 12.23): the guest shoots the subway's gas tank; its hit goes to the host,
    which takes it on its own tank and tells the guests; the tank leaks and blows up on both; the host's explosion is replayed on the
    guest (whose own is not started) and hurts the guest's body where it stands (the remote body placed at its owner's height, not
    left on the rails under the platform), and the guest takes that damage once, from the host."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest",
        # (the room's roaming zombie is moved off, 20 m away: chasing the guest, the nearest player since T534, it spoilt the shots)
        [*wog, "--start", "7,-7,55.5,-90", "--zplace", "Roaming_00,-12.2,-14.278,60.92,0", "--every", "10", "--destructibles",
         "--explosions", "--input", "700 ."],
        [*wog, "--start", "8.44,-1,55.5,90", "--give", "WPN_HandGunBrowningMP_Entity,3,0", "--drc-level", "2", "--every", "10",
         "--destructibles", "--explosions", "--input", "120 .;1 . 0,75;60 RMB;2 RMB+LMB;500 ."], 700)
    sent = re.findall(r"coop guest destructible hit sent key=(\w+)", guest_text)
    assert sent, "the guest's shot never hit the tank"
    key = sent[0]
    assert re.search(rf"coop host destructible hit from=1 key={key} damage=\S+ delivered=1", host_text), "the host did not take the guest's hit"
    assert re.search(rf"coop guest destructible paf key={key} hitter=1", guest_text), "the host did not tell the guest of the hit"
    for name, text in (("host", host_text), ("guest", guest_text)):
        assert re.search(rf"destructible \S+ \({key}\) .* destroyed 1", text), f"the tank was not destroyed on the {name}"
    explosions = re.findall(r"coop host explosion model=(\w+)", host_text)
    replayed = re.findall(r"coop guest explosion model=(\w+) weapon=\S+ at=\S+ started=1", guest_text)
    assert explosions and replayed == explosions, f"the guest did not replay the host's explosions: {explosions} / {replayed}"
    taken = re.findall(r"coop guest damage from zombie=00000000 type=(\S+) damage=\S+ delivered=1", guest_text)
    assert len(taken) == 1, f"the guest did not take the explosion's damage once: {taken}"
    print("ok    the guest's shot blows up the host's tank, the explosion is the host's on both machines and hurts the guest once")


def zombie_fire_shown(temp):
    """A zombie on fire (docs/after-finishing/coop.md 12.23): a burning paf on the host sets its zombie alight (BehaviourBurn, the
    host's only); the guest's replica of it burns too, from the zombie states' flag, for as long as the host's does."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest",
        [*wog, "--start", "-12.2,-14.278,60.92,180", "--zombies", "--zombie", "Roaming_00", "--omniscient", "Roaming_00",
         "--zpaf", "0x300,5,1,0,1.0,10,1", "--every", "40", "--input", "900 ."],
        [*wog, "--start", "7,-7,55.5,-90", "--every", "40", "--input", "900 ."], 900)
    burning = set(re.findall(r"coop host zombie t=\d+ key=(\w+) .* burning=1", host_text))
    assert burning, "no zombie caught fire on the host"
    shown = re.findall(r"coop guest zombie fire key=(\w+) burning=([01])", guest_text)
    assert any(k in burning and b == "1" for k, b in shown), f"the guest's zombie did not catch fire: {shown}"
    print("ok    a zombie set on fire on the host burns on the guest")


def throw_shared(temp):
    """Thrown things (docs/after-finishing/coop.md 12.23): the host throws a grenade and the guest a molotov. Each throw is named to the
    other machine, which launches the same projectile from its body of the thrower; the guest's copy of the host's grenade follows the
    host's path (its places from the host within kThrownCorrectDistance); the host's projectile of the guest's molotov is the session's:
    its fire is the host's, replayed on the guest, as the grenade's explosion is, and the guest starts no explosion of its own."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    throw = lambda item: ["--give-item", f"{item},1", "--input", "60 .;1 WheelDown;90 .;45 RMB;2 RMB+LMB;600 ."]
    host_text, guest_text = session(
        temp, "host", "guest", [*wog, "--start", "4,-5.4,55.5,90", "--every", "10", "--explosions", *throw(81)],
        [*wog, "--start", "7,-7,55.5,90", "--every", "10", "--explosions", *throw(82)], 800)
    for text, other, weapon, who in ((host_text, guest_text, "81", 0), (guest_text, host_text, "82", 1)):
        sent = re.search(rf"coop throw sent serial=(\d+) weapon={weapon} at=(\S+) velocity=(\S+)", text)
        assert sent, f"player {who}'s throw of {weapon} was not named"
        shown = re.search(rf"coop throw shown of={who} serial={sent[1]} weapon={weapon} at=(\S+) velocity=(\S+) made=1", other)
        assert shown and shown[1] == sent[2] and shown[2] == sent[3], f"the other machine did not launch player {who}'s {weapon} as thrown"
    offs = [float(o) for o in re.findall(r"coop guest thrown of=0 serial=\d+ at=\S+ off=(\S+)", guest_text)]
    assert len(offs) > 10 and sorted(offs)[len(offs) // 2] < 0.3, f"the guest's grenade does not follow the host's: {offs[:6]}"
    explosions = re.findall(r"coop host explosion model=(\w+) weapon=(\d+)", host_text)
    assert ("5AD0296D", "81") in explosions and ("5AD0402A", "82") in explosions, f"the host did not start both throws' effects: {explosions}"
    replayed = re.findall(r"coop guest explosion model=(\w+) weapon=(\d+) at=\S+ started=1", guest_text)
    assert replayed == explosions, f"the guest did not replay the host's effects: {explosions} / {replayed}"
    print("ok    a throw is launched on every machine from the thrower's body, the copies follow the host's, and its effect is the host's")


def ragdoll_impulse(temp):
    """Disable a leg, then hit the grounded zombie. Replay each knockback once on the same part."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host, guest = session(
        temp, "host", "guest",
        [*place, "--start", "3.99,5,55.5,-90", "--local-second", "1", "--zombie", "Roaming_00",
         "--zpaf", "0x100,150,1,1,2,0.5,1", "--zpaf", "0x100,10,1,3,3.5,1,5", "--melee", "--input", "650 ."],
        [*place, "--start", "0.5,9.0,55.5,-90", "--input", "650 ."], 650)
    sent = re.findall(r"coop host ragdoll impulse part=(\d+)", host)
    received = re.findall(r"coop guest ragdoll impulse key=\w+ part=(\d+)", guest)
    assert "3" in sent and sent == received, f"knockback events differ: {sent} vs {received}"
    print(f"ok    guest replayed {len(sent)} knockback impulses on the matching body parts")


def ragdoll_gore_shown(temp):
    """A zombie's death on the guest's screen (docs/after-finishing/coop.md 12.23): the host kills its zombie with a shot to the head; the
    guest's copy of it takes the same gore (the cut and the splash, CharacterVFX's calls named by the host), the same ragdoll commands
    (limp at the host's moment), and falls by its own physics (sparse hip anchors correct large discrepancies); the corpse
    stays (a dead zombie is still named, so the guest's copy is not removed as gone)."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(
        temp, "host", "guest",
        [*wog, "--start", "3.99,9,55.5,270", "--local-second", "4", "--zombie", "Roaming_00", "--zpaf", "0x100032,400,6,6,9,1,1",
         "--every", "60", "--melee", "--input", "960 ."],
        [*wog, "--start", "6,9,55.5,270", "--every", "60", "--input", "960 ."], 960)
    gore_host = re.findall(r"coop host gore kind=(\d) bone=(\w+)", host_text)
    assert gore_host, "the host's kill made no gore"
    keys = set(re.findall(r"coop guest gore key=(\w+)", guest_text))
    assert len(keys) == 1, f"the gore went to {keys}"
    key = keys.pop()
    gore_guest = re.findall(rf"coop guest gore key={key} kind=(\d) bone=(\w+)", guest_text)
    assert gore_guest == gore_host, f"the guest's gore is not the host's: {gore_host} / {gore_guest}"
    commands = lambda text, who: [c for c in re.findall(rf"coop {who} ragdoll command (?:key={key} )?command=(\d+) value=\S+", text) if c in ("50", "51")]
    assert commands(guest_text, "guest") and commands(guest_text, "guest") == commands(host_text, "host")[-len(commands(guest_text, "guest")):], \
        "the guest's ragdoll took other commands than the host's"
    assert re.search(rf"coop host ragdoll key={key} .*dead=1", host_text), "missing corpse anchor"
    turns = re.findall(rf"coop guest ragdoll turn key={key} radians=(\S+) share=(\S+) dead=1", guest_text)
    # At 60 Hz even a half-turn mismatch gets at most 0.8 rad/s plus trace rounding.
    assert turns and all(0 < float(a) <= 3.142 and 0 <= float(b) and float(a) * float(b) < 0.016
                         for a, b in turns), turns[:4]
    assert f"coop guest ragdoll snapped key={key}" not in guest_text, "ordinary knockdown teleported"
    settled = False
    for event in re.finditer(rf"coop guest ragdoll (settled|resume|turn|own) key={key}(?: moved=(\S+))?", guest_text):
        if event[1] == "resume":
            assert settled and float(event[2]) >= 0.45, "corpse woke for minor host drift"
            settled = False
        else:
            assert not settled, "corpse kept correcting after settling"
            settled = event[1] == "settled"
    assert settled, "corpse never settled"
    assert f"coop guest zombie corpse key={key}" in guest_text, "guest never applied the death"
    assert f"coop guest zombie gone key={key}" not in guest_text, "host retired the corpse early"
    assert f"coop guest zombie removed key={key}" not in guest_text, "the guest's copy of the corpse was removed"
    print("ok    a zombie's death shows on the guest: the host's gore and ragdoll commands, its own fall, and the corpse kept")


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


def guest_travel(temp):
    """Use the shipped manhole and exit door with the host far away. Only the host presses skip."""
    common = ["--wog", "M01M02_SafeHouseRoomToSUB", "--give-item", "520,1,0", "--give-item", "532,1,0",
              "--drc-level", "2,10", "--shortcut", "2,20", "--flow"]
    travel = "90 .;20 0,10;5 .;1 e;60 .;20 pad:lx=32000;60 .;1 e;30 .;1 e;450 ."
    door = ["--wog", WOG, "--mission", "activate,2,1,0.1", "--flow"]
    for name, base, host_at, guest_at, script, mode in [
            ("sewer", common, "-83.3,-6.8,57.913,-90", "-77.91,-8.42,58.03,240", travel, 3),
            ("exit", door, "7,-7,55.5,-90", "-34.17,-50.4,60.9,270", "115 .;2 E;600 .", 5)]:
        host, guest = session(temp, name + "-host", name + "-guest",
                              [*base, "--start", host_at, "--input", "390 .;3 Enter;50 .;3 Enter;50 .;3 Enter;220 ."],
                              [*base, "--start", guest_at, "--input", script], 720)
        change = re.search(rf"coop host area serial=1 state=(\w+) map=(\d+) mode={mode}", host)
        assert change, f"guest {name} did not start party travel"
        assert f"coop guest area followed serial=1 state={change[1]} map={change[2]}" in guest
        for trace in (host, guest):
            assert "coop area ready serial=1" in trace and "coop area resumed serial=1" in trace
            assert "coop load wait timed out" not in trace
        stream = re.search(r"coop host stream state=(\w+) serial=(\d+)", host.split("coop area resumed serial=1", 1)[1])
        assert stream and f"coop guest stream ready state={stream[1]} serial={stream[2]}" in guest
        print(f"ok    guest {name}, host skips and both finish loading")


def raven_chute(temp):
    """A guest starts the chute while both players are in the upper room."""
    base = ["--wog", "M08_RavensFlattoRavensFlatSASS", "--every", "30", "--flow",
            "--start", "120,62,19,0", "--input", "750 ."]
    host, guest = session(temp, "chute-host", "chute-guest", base,
                          [*base, "--teleport", "2,120.48,59.45,19.55,0"], 750)
    for trace in (host, guest):
        assert "event key=A6D02BAE started" in trace
        assert "M08_RavensFlattoRavensFlatSAS2.wog" in trace
        assert re.search(r"coop shown body .* z=-11\.", trace), "peer never landed"
    assert "coop guest stream ready state=ADD19CD0" in guest
    print("ok    Raven's Flat chute, both land after collision world replacement")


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
    # the chat's system lines of it (coop.md 12.26): told by the host to everyone
    for who, text in (("host", host_text), ("guest", guest_text)):
        died, reborn = text.find('coop chat "Guest died" (system)'), text.find('coop chat "Guest was reborn" (system)')
        assert 0 <= died < reborn, f"the {who}'s chat did not tell the guest's death and rebirth (at {died}, {reborn})"
    print("ok    the chat tells both players that the guest died and was reborn")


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
    packets = [(int(n), int(size)) for n, size in re.findall(r"coop zombie packet count=(\d+) bytes=(\d+)", host_text)]
    assert packets and all(7 + 37*n <= size <= min(1200, 7 + 61*n) for n, size in packets)
    assert any(size < 7 + 61*n for n, size in packets), "no zombie snapshots used compact fields"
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


def chat(temp):
    """The chat (docs/after-finishing/coop.md 12.26): Y opens a line, Enter says it, Esc drops it; a line goes through the host, which
    names its sayer and tells everyone; the host tells who joined. While a line is typed the keys are its own: the guest's W types a
    letter and does not walk, its Esc drops the line and opens no pause menu; let go, W walks again."""
    from check_coop_lobby import typed
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    # (the guest's steps, each (frames, keys): its frame counts kept to find the typed W's frames)
    steps = [(120, "."), (1, "Y"), (1, ".")] + [tuple(step.split(" ", 1)) for step in typed("hello").split(";")] + \
        [(1, "Enter"), (60, "."), (1, "Y"), (1, ".")] + [tuple(step.split(" ", 1)) for step in typed("nope").split(";")] + \
        [(1, "Esc"), (60, "."), (1, "Y"), (1, "."), (60, "W"), (1, "Esc"), (60, "."), (60, "W"), (200, ".")]
    steps = [(int(frames), keys) for frames, keys in steps]
    typing_w = sum(frames for frames, _ in steps[:steps.index((60, "W"))])
    walking_w = sum(frames for frames, _ in steps[:len(steps) - 2])
    frames = sum(frames for frames, _ in steps)
    host_script = "300 .;1 Y;1 .;" + typed("hi") + f";1 Enter;{frames} ."
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "7,-7,55.5,-90", "--input", host_script],
                                    [*wog, "--start", "-12.2,-11.5,60.92,270", "--every", "5",
                                     "--input", ";".join(f"{n} {k}" for n, k in steps)], frames + 320)
    for who, text in (("host", host_text), ("guest", guest_text)):
        assert 'coop chat "Guest: hello"' in text, f"the guest's line did not reach the {who}'s chat"
        assert 'coop chat "Host: hi"' in text, f"the host's line did not reach the {who}'s chat"
        assert "nope" not in text, f"the line the guest dropped (Esc) reached the {who}'s chat"
    assert 'coop chat "Guest joined" (system)' in host_text, "the host's chat did not tell that the guest joined"
    assert "coop pause opened" not in guest_text, "the Esc that dropped the guest's line opened its pause menu"
    rows = own_rows(guest_text)
    still = [r for r in rows if typing_w < r[0] <= typing_w + 60]
    walk = [r for r in rows if walking_w < r[0] <= walking_w + 60]
    assert still and walk, "no rows of the guest"
    typed_moved = max(math.dist(still[0][1:], r[1:]) for r in still)
    walked = math.dist(walk[0][1:], walk[-1][1:])
    assert typed_moved < 0.05, f"the guest walked {typed_moved:.2f} m while W was typed into its chat line"
    assert walked > 1.0, f"the guest did not walk after its chat line ended ({walked:.2f} m)"
    print(f"ok    the chat: the guest's and the host's lines reach both, a dropped one neither, the host tells who joined; "
          f"W typed does not walk ({typed_moved:.2f} m), let go it does ({walked:.1f} m)")


def pause_all(temp):
    """The pauses (docs/after-finishing/coop.md 12.27): the host opens its pause menu, its tag of the guest goes at once (no tag over a
    pause menu or any other full-screen state) and comes back when it closes; the world runs on under one player's pause and is frozen
    only while everyone's is open (the guest's too): the host's zombies stand still then, on both machines, and move again as soon
    as the guest closes its pause."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    # (all of it before the room's zombies reach anyone: they kill the guest after frame 600)
                                    [*wog, "--start", "7,-7,55.5,-90", "--mouse", "--input", "100 .;1 Esc;250 .;1 Esc;150 ."],
                                    [*wog, "--start", "4,-5.4,55.5,90", "--input", "160 .;1 Esc;100 .;1 Esc;240 ."], 502)
    tags = re.findall(r"^coop name tags: (.*)$|^(coop pause opened)", host_text, re.M)
    order = ["pause" if t[1] else ("shown" if t[0].strip() else "none") for t in tags]
    assert "pause" in order, "the host's pause did not open"
    at = order.index("pause")
    assert "shown" in order[:at], f"the host showed no tag of the guest before its pause: {order}"
    assert order[at + 1:at + 2] == ["none"], f"the host's tag of the guest stayed over its pause menu: {order}"
    assert "shown" in order[at + 2:], f"the tag did not come back after the pause closed: {order}"
    cursor = re.findall(r"mouse held \d centred (\d)", host_text.split("coop pause opened", 1)[1])
    assert cursor == ["0", "1"], f"cursor should release on pause and recapture on resume, got {cursor}"
    frozen = host_text.find("coop world frozen: everyone is paused")
    again = host_text.find("coop world runs again", frozen)
    assert frozen >= 0, "the world was not frozen with both pause menus open"
    assert again > frozen, "the world did not run again when the guest closed its pause"
    assert "coop world frozen (the host's)" in guest_text and "coop world runs again (the host's)" in guest_text, \
        "the guest's world did not freeze and run again with the host's"
    # before the freeze (the host alone paused) the zombies moved; from the freeze to the run again none did
    states = [(m.start(), m[1], float(m[2]), float(m[3])) for m in re.finditer(
        r"coop host zombie t=\d+ key=(\w+) n=0 x=(\S+) y=(\S+)", host_text)]
    def last_before(position):
        found = {}
        for where, key, x, y in states:
            if where < position:
                found[key] = (x, y)
        return found
    def first_after(position):
        found = {}
        for where, key, x, y in states:
            if where > position and key not in found:
                found[key] = (x, y)
        return found
    # (from the first states after the freeze: the frame it is decided in has already moved them)
    paused_alone = host_text.find("coop pause opened")
    before, at_freeze, at_run = last_before(paused_alone), first_after(frozen), last_before(again)
    moved_alone = max((math.dist(before[k], at_freeze[k]) for k in before if k in at_freeze), default=0.0)
    moved_frozen = max((math.dist(at_freeze[k], at_run[k]) for k in at_freeze if k in at_run), default=0.0)
    assert moved_alone > 0.1, f"no zombie moved under the host's pause alone ({moved_alone:.2f} m)"
    assert moved_frozen < 0.01, f"a zombie moved while everyone was paused ({moved_frozen:.2f} m)"
    print(f"ok    the pauses: the tag goes under the pause menu and comes back; the world runs under one pause (a zombie "
          f"moved {moved_alone:.1f} m), is frozen under everyone's ({moved_frozen:.2f} m) and runs again")


AMMO = "PFB_Pick_Ammo_Handgun($DAD)_4.obj"  # the Safe House subway's pistol ammo, 5 rounds, by the room's door


def inventory_rows(text):
    """The --inventory lines' items (type, count) per frame: [(frame, [(type, count)])]"""
    return [(int(m[1]), [(int(t), int(c)) for t, c in re.findall(r"\d+:(\d+) (\d+)/\d+", m[2])])
            for m in re.finditer(r"^\s*(\d+)\s+\S+ inventory nb .*?\|(.*)\| items", text, re.M)]


def ammo_rounds(text):
    """The pistol ammo (101) the run's last inventory line holds"""
    rows = inventory_rows(text)
    return sum(count for kind, count in rows[-1][1] if kind == 101) if rows else 0


def pickup_claim(temp):
    """The items (docs/after-finishing/coop.md 12.28): a guest's use of a pickup is a claim the host decides. The guest presses E
    on the subway's pistol ammo: the host takes it (its record, its triggers) and grants it; the guest's inventory gets the five
    rounds, the host's none, and the pickup is gone on both machines."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "7,-7,55.5,-90", "--inventory", "--every", "600", "--input", "500 ."],
                                    [*wog, "--start", "12.6,-12.3,55.5,0", "--inventory", "--every", "600",
                                     "--input", "100 .;20 . 0,12;30 E;200 ."], 500)
    assert re.search(r"coop pickup claim sent id=\w+ type=101", guest_text), "the guest's E on the ammo sent no claim"
    assert re.search(r"coop pickup claim from=1 id=\w+ type=101 granted", host_text), "the host did not grant the guest's claim"
    assert re.search(r"coop pickup taken id=\w+ type=101", host_text), "the host did not take the pickup"
    assert re.search(r"coop pickup granted id=\w+ type=101 count=5", guest_text), "the grant did not reach the guest"
    assert ammo_rounds(guest_text) == 5, f"the guest's inventory has {ammo_rounds(guest_text)} pistol rounds, not the five"
    assert ammo_rounds(host_text) == 0, f"the host's inventory got {ammo_rounds(host_text)} pistol rounds too"
    print("ok    a guest's pickup is a claim: the host takes the ammo and grants it, five rounds in the guest's inventory, none "
          "in the host's")


def pickup_first(temp):
    """The items (docs/after-finishing/coop.md 12.28): nothing is had twice. The host and the guest stand at the ammo and both press
    E, the host first: the host has it, the guest's copy goes as the host takes it (or the guest's late claim is refused), and the
    guest's inventory gets nothing."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "12.6,-12.0,55.5,0", "--inventory", "--every", "600",
                                     "--input", "100 .;20 . 0,12;30 E;350 ."],
                                    [*wog, "--start", "12.6,-12.6,55.5,0", "--inventory", "--every", "600",
                                     "--input", "100 .;20 . 0,12;60 .;30 E;200 ."], 500)
    assert ammo_rounds(host_text) == 5, f"the host, first, did not get the ammo ({ammo_rounds(host_text)} rounds)"
    assert ammo_rounds(guest_text) == 0, f"the guest got the ammo the host had taken ({ammo_rounds(guest_text)} rounds)"
    assert re.search(r"coop pickup taken id=\w+ type=101", host_text), "the host's own pickup was not told"
    gone = re.search(r"coop pickup gone id=\w+$", guest_text, re.M)
    refused = re.search(r"coop pickup claim from=1 id=\w+ refused: gone", host_text)
    assert gone or refused, "the guest's copy did not go and its claim was not refused"
    print(f"ok    the first take wins: the host has the five rounds, the guest none "
          f"({'its copy went with the host' + chr(39) + 's take' if gone else 'its late claim refused'})")


def three_players(temp):
    """Three in a session (docs/after-finishing/coop.md 12.29: the friend's test is up to four): a host and two guests in one room. The
    host makes a body for each guest, each guest makes the two others' bodies, the host tells both joins, and the second guest's chat
    line reaches all three machines."""
    from check_coop_join import start_in as start_folder
    from check_coop_lobby import typed
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    for process in processes:
        if process.poll() is None:
            process.kill()
    processes.clear()
    host, host_out = start_folder(temp / "host", [*wog, "--start", "7,-7,55.5,-90", "--every", "600", "--input", "900 .",
                                                  "--coop-host", "0,Host"])
    port = int(wait_for(host_out, r"coop listening port=(\d+)", host, 120)[1])
    second, second_out = start_folder(temp / "second", [*wog, "--start", "4,-5.4,55.5,90", "--every", "600", "--input", "800 .",
                                                        "--coop-join", f"127.0.0.1:{port},Second"])
    wait_for(second_out, r"coop joined as player 1", second, 120)
    third, third_out = start_folder(temp / "third", [*wog, "--start", "5,-6.5,55.5,0", "--every", "600", "--input",
                                                      "300 .;1 Y;1 .;" + typed("hi") + ";1 Enter;400 .",
                                                      "--coop-join", f"127.0.0.1:{port},Third"])
    try:
        for process in (host, second, third):
            finish(process, 300)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
    texts = {name: out.read_text(errors="replace") for name, out in (("host", host_out), ("second", second_out),
                                                                     ("third", third_out))}
    assert "coop joined as player 2" in texts["third"], "the third player was not let in as player 2"
    for player in (1, 2):
        assert f"coop host body made for player {player}" in texts["host"], f"the host made no body for player {player}"
    for name in ("second", "third"):
        slots = set(re.findall(r"coop guest body made for slot (\d+)", texts[name]))
        assert len(slots) >= 2, f"the {name} player did not make both other players' bodies: slots {sorted(slots)}"
    assert 'coop chat "Second joined" (system)' in texts["host"] and 'coop chat "Third joined" (system)' in texts["host"], \
        "the host's chat did not tell both joins"
    for name, text in texts.items():
        assert 'coop chat "Third: hi"' in text, f"the third player's line did not reach the {name}'s chat"
    print("ok    three players: the host makes both guests' bodies, each guest makes the two others', the joins are told and a chat "
          "line reaches all three")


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
    # it chases the nearest player (T534): the guest, standing 9 m from it, which it reaches under the pause; frozen it stays 4 m off
    guest_at = (7.0, -7.0)
    moved = len(paused) > 10 and (math.dist(paused[0][1:], paused[-1][1:]) > 3.0
                                  or (math.dist(paused[0][1:], guest_at) > 3.0 and math.dist(paused[-1][1:], guest_at) < 2.0))
    assert moved, "the host's zombie stood still under the host's pause"
    feet = [(float(m[2]), float(m[3])) for m in re.finditer(
        r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+[-\d.]+\s", host_text, re.M) if int(m[1]) > 210]
    assert len(feet) > 5 and max(math.dist(f, (-12.2, -14.278)) for f in feet) < 1.0, \
        "the host's player moved under its pause menu (its input is locked)"
    assert gaps(guest_text, r"coop guest batch host=(\d+)") < 400, "the host's zombie states stopped under a pause"
    assert gaps(host_text, r"coop host pose from=1 seq=\d+ sent=\d+ at=(\d+)") < 400, "the guest's poses stopped under its pause"
    print("ok    a pause (the host's, the guest's) and a focus loss leave the world and the link running")


def c4_wall(temp):
    """Either player plants the Front Swamp charge. Both see one explosion and an open path."""
    common = ["--wog", "M04M05_FrontSwampSASStoFrontSwamp", "--profile", "rebirth",
              "--give-item", "512,1,60", "--c4", "--every", "30"]
    plant = common + ["--start", "-164.0,-50.6,-6.157,196", "--input", "150 .;2 E;540 ."]
    watch = common + ["--start", "-161.0,-50.6,-6.157,196", "--input", "720 ."]
    for owner, host, guest in (("host", plant, watch), ("guest", watch, plant)):
        h, g = session(temp, owner + "-host", owner + "-guest", host, guest, 720)
        for log in (h, g):
            rows = [row for row in log.splitlines() if " c4 5F10C6E0 " in row]
            assert any("available 0 prompt 0 timer 4." in row for row in rows)
            assert "exploded 1 available 0 prompt 0" in rows[-1] and "charge 0 collision 0 visuals 2" in rows[-1]
        assert h.count("coop host explosion model=44D05CB3") == g.count("coop guest explosion model=44D05CB3") == 1
    print("ok    host and guest C4 plants open the wall on both machines")


def tower_beach_approach(temp):
    """The direct co-op launcher skips M09. The actual catacombs exit must release both aircraft."""
    from check_helicopter_attachments import tracks
    place = ["--wog", "M10_TowerBeachtoTowerSAS1", "--start", "-238.28,-49.87,-20,90",
             "--seq", "--object-state", "Helico", "--sound-sources", "--every", "30", "--input", "660 ."]
    host, guest = session(temp, "host", "guest",
                          [*place, "--teleport", "3,-220,-59,-16.8,90", "--zpaf", "0x100,5000,1,6,3.25,0.2,30"],
                          place, 660)
    assert "seq SEQSAV_Helico_Start.obj all complete" in host, "catacombs exit did not start the approach"
    for log in (host, guest):
        states = tracks(log, "Helico")["Helico"]
        assert not any(a or r for frame, a, r, _ in states if 30 <= frame < 180), "parked aircraft visible"
        flight = [p for frame, a, r, p in states if frame > 180 and a and r]
        assert len(flight) >= 2 and abs(flight[-1][1] - flight[0][1]) > 5, "aircraft never flew"
        assert re.search(r"^\s*[3-6]\d\d\s+[\d.]+ ambient source kit Helico\.obj GPE_Helicopter_Lp", log, re.M)
    print("ok    Tower Beach co-op catacombs exit starts the helicopter on both peers")


def tower_helicopter_rebirth(temp):
    """Fall on the beach, respawn, then release the approach as the catacombs exit would."""
    from check_helicopter_attachments import tracks

    place = ["--wog", "M09M10_FrontSwampSAS1toFrontSwamp", "--start", "-100.68,-45.92,-4.997,270",
             "--mission", "activate,10,8,0", "--every", "20", "--object-state", "Helico", "--sound-sources",
             "--flow", "--custom-bits", "LD_ZDE_Helico_Start,1,0,20"]
    host, guest = session(temp, "host", "guest", [*place, "--area-change", "M10_TowerSAS1toTowerBeach,10,2"],
                          [*place, "--teleport", "7,-206,-108,-4,270", "--input", "980 .;2 Enter;200 .;2 Enter;216 ."], 1400)
    assert re.search(r"coop rebirth in the session's area state=\w+ map=10\b", guest)
    for log in (host, guest):
        states = tracks(log, "Helico")["Helico"]
        dormant = [(a, r) for frame, a, r, _ in states if 980 <= frame < 1200]
        assert dormant and not any(a or r for a, r in dormant), "parked helicopter appeared at rebirth"
        assert any(a and r for frame, a, r, _ in states if frame > 1200), "approach failed after rebirth"
        rotors = [int(f) for f in re.findall(r"^\s*(\d+)\s+[\d.]+ ambient source kit Helico\.obj GPE_Helicopter_Lp\.set", log, re.M)]
        assert not any(980 <= f < 1200 for f in rotors) and any(f >= 1200 for f in rotors), rotors
    print("ok  Tower helicopter stays hidden and silent through rebirth until the approach")


def host_death(temp):
    """The host dies (a zombie goes for it, the guest is far): its link goes on through the death screen (the guest keeps getting
    the zombies, the host the guest's poses), and the host's rebirth is in the session's area with the guest staying where it is
    (coop.md 12.38), the bodies made again."""
    wog = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest",
                                    [*wog, "--start", "7,-7,55.5,-90", "--zombies", "--zombie", "Roaming_00", "--omniscient",
                                     "Roaming_00", "--every", "40", "--input", "2600 .;2 Enter;2500 ."],
                                    [*wog, "--start", "-12.2,-14.278,60.92,180", "--input", "5200 ."], 5100)
    assert "REBIRTH_Cine.wor" in host_text, "the host did not die and be reborn"
    assert gaps(guest_text, r"coop guest batch host=(\d+)") < 1500, "the host's link stopped through its death"
    assert gaps(host_text, r"coop host pose from=1 seq=\d+ sent=\d+ at=(\d+)") < 1500, "the guest's poses stopped through the host's death"
    # (a rebirth is in the session's area and the others stay where they are: coop.md 12.38)
    assert "coop rebirth in the session's area" in host_text, "the host's rebirth was not in the session's area"
    assert not re.search(r"coop guest area followed serial=\d+", guest_text), "the guest followed the host's rebirth"
    assert guest_text.count("coop guest body made for slot 1") >= 2, "the guest did not make the host's body again"
    assert host_text.count("coop host body made for player 1") == 2, "the host did not make the guest's body again"
    print("ok    the host's death does not stop the link; it is reborn in the session's area and the guest stays")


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
    """Ordinary looks turn the chest and head in both directions using the scanner curves."""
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
        spine_turn = sum(sign * (r[2] - spine0) for r in settled) / len(settled)
        want = 0.6 * sum(abs(r[0]) for r in settled) / len(settled)
        assert head_turn >= want, f"looking {name} the head turned {head_turn:.0f} degrees, the look {want / 0.6:.0f}"
        assert 9.0 < spine_turn < 40.0, f"looking {name} the upper spine leaned {spine_turn:.0f} degrees"
    print("ok    the head and spine both follow the vertical look")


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
    swung them back into the head and the arms behind it: 40 cm), both elbows can bend to keep the wrists on the gun without stretching either arm."""
    import math
    import statistics
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    sweep = "150 .;30 RMB;40 RMB 0,-60;240 RMB 0,6;240 RMB 0,-6;60 RMB;100 ."
    for weapon, gun in (("WPN_HandGunBrowningMP_Entity", True), ("WPN_ShotGun01_Entity", True), ("WPN_BaseballBat_Entity", False)):
        (temp / weapon).mkdir()
        host_text, _ = session(temp / weapon, "host", "guest", [*place, "--start", "7,-7,55.5,-90", "--input", "860 ."],
                               [*place, "--start", "4,-5.4,55.5,90", "--give", weapon, "--input", sweep], 860)
        rows = []
        for m in re.finditer(r"coop body arms points=(\S+) look=(\S+) shoulders=(\S+) elbows=(\S+) hands=(\S+) facing=(\S+) chest=(\S+)", host_text):
            v = [[float(x) for x in g.split(",")] for g in m.groups()]
            rows.append(dict(points=v[0], look=v[1], shoulders=(v[2][0:3], v[2][3:6]), elbows=(v[3][0:3], v[3][3:6]),
                             hands=(v[4][0:3], v[4][3:6]), facing=v[5], chest=v[6]))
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
        # The chest now moves with pitch. Measure shoulder displacement relative to that moving joint.
        rest = [statistics.median(r["shoulders"][s][k] - r["chest"][k] for r in level) for s in (0, 1) for k in (0, 1, 2)]
        # how far the shoulder joints are ahead of the feet along the facing at a level aim (the user found them too far back)
        forward = statistics.median(dot([(a + b) / 2 for a, b in zip(*r["shoulders"])], flat(r)) for r in level)
        worst_shift = worst_reach = worst_pitch = 0.0
        worst_back = 1.0
        flexions = ([], [])
        for r, p in zip(rows, looks):
            ahead = flat(r)
            for side in (0, 1):
                shoulder, elbow, hand = r["shoulders"][side], r["elbows"][side], r["hands"][side]
                worst_shift = max(worst_shift, math.dist(sub(shoulder, r["chest"]), rest[3 * side:3 * side + 3]))
                worst_back = min(worst_back, dot(sub(hand, shoulder), ahead))
                upper, fore = sub(elbow, shoulder), sub(hand, elbow)
                flexions[side].append(math.degrees(math.acos(max(-1.0, min(1.0, dot(upper, fore) / (math.hypot(*upper) * math.hypot(*fore)))))))
                worst_reach = max(worst_reach, math.hypot(*sub(hand, shoulder)) - math.hypot(*upper) - math.hypot(*fore))
        if gun:
            # Check the shoulder against the chest, even when the grip stays perfectly steady.
            def left_offset(r):
                x, y, _ = sub(r["shoulders"][1], r["chest"])
                fx, fy, _ = flat(r)
                return y * fx - x * fy
            outside = min(map(left_offset, rows))
            assert outside > 0.05, f"{weapon}: left shoulder collapsed toward the chest ({outside * 100:.1f} cm)"
            lengths = [math.dist(r["elbows"][1], r["hands"][1]) for r in rows]
            assert max(lengths) - min(lengths) < 0.01, f"{weapon}: support forearm stretched while aiming"
        # the weapon against the look once the look has held still (the arms follow a turn at their own rate)
        for i in range(20, len(rows)):
            if gun and max(looks[i - 20:i + 1]) - min(looks[i - 20:i + 1]) < 1.5:
                worst_pitch = max(worst_pitch, abs(pitch(rows[i]["points"]) - looks[i]))
        name = weapon.split("_")[1]
        least_flex = min(min(f) for f in flexions)
        most_flex = max(max(f) for f in flexions)
        # Both elbows now bend to preserve the grip as the torso turns.
        flex_spread = max(flexions[0]) - min(flexions[0])
        support_spread = max(flexions[1]) - min(flexions[1])
        gaps = [math.dist(*r["hands"]) for r in rows]
        gap_spread = max(gaps) - min(gaps)
        print(f"  {name}: look {min(looks):.0f}..{max(looks):.0f} deg; weapon off the look's pitch at most {worst_pitch:.1f} deg; "
              f"shoulders moved at most {100 * worst_shift:.1f} cm, {100 * forward:.1f} cm ahead of the feet at a level aim; hands ahead of the shoulders at least {100 * worst_back:.1f} cm; "
              f"elbow flexion {least_flex:.0f}..{most_flex:.0f} deg (the trigger arm's changed by at most {flex_spread:.1f}, the support "
              f"arm's {support_spread:.1f} with the hands' gap changed {100 * gap_spread:.1f} cm); reach past the arm "
              f"{100 * worst_reach:.2f} cm")
        # (a shoulder joint rises and moves with the shoulder blade as the arm goes up, by up to about 10 cm)
        # (the aimed lean of coop.md 12.23 adds a little to it: 13 cm still catches the 40 cm swing it guards against)
        assert worst_shift < 0.13, f"{name}: the shoulders are swung off the body ({100 * worst_shift:.1f} cm) as the aim pitches"
        # aimed, the shoulders lean forward over the feet (the clip's chest held them 18 to 26 cm behind: coop.md 12.23)
        assert forward > -0.16, f"{name}: the aimed shoulders are {-100 * forward:.1f} cm behind the feet"
        assert worst_back > -0.05, f"{name}: a hand went behind its shoulder ({100 * worst_back:.1f} cm) as the aim pitches"
        if gun:
            def right_offset(r):
                x, y, _ = sub(r["shoulders"][0], r["chest"])
                fx, fy, _ = flat(r)
                return x * fy - y * fx
            assert min(map(right_offset, rows)) > 0.05, f"{name}: right shoulder collapsed toward the chest"
            for joint, end in (("shoulders", "elbows"), ("elbows", "hands")):
                lengths = [math.dist(r[joint][0], r[end][0]) for r in rows]
                assert max(lengths) - min(lengths) < 0.01, f"{name}: trigger arm stretched while aiming"
        else:
            # Melee IK bends both elbows to preserve the grip through pitch changes.
            for side in (0, 1):
                for joint, end in (("shoulders", "elbows"), ("elbows", "hands")):
                    lengths = [math.dist(r[joint][side], r[end][side]) for r in rows]
                    assert max(lengths) - min(lengths) < 0.01, f"{name}: arm {side} stretched while aiming"
        assert support_spread < 3.0 or gap_spread < 0.03, \
            f"{name}: the support elbow bends {support_spread:.1f} degrees and its hand leaves the weapon ({100 * gap_spread:.1f} cm)"
        assert most_flex <= 145.0 or name == "ShotGun01", f"{name}: an elbow bends {most_flex:.0f} degrees"
        assert worst_reach < 0.01, f"{name}: a hand is past its arm's reach ({100 * worst_reach:.2f} cm)"
        if gun:
            assert worst_pitch < 8.0, f"{name}: the weapon's pitch is {worst_pitch:.1f} degrees off the look's"
    print("ok    the other player's aimed arms follow the look from all the way down to all the way up, the shoulders on the body")


def ladder_shared(temp):
    """A pull-down ladder is the host's (docs/after-finishing/coop.md 12.23): the guest pulls the Palace's ladder down (its use of the top
    goes to the host, which unfolds its own and names it), the guest's copy unfolds from the host's word; then the other way round, the
    host pulls it and the guest's unfolds."""
    place = ["--wog", "M06_PalacetoPalaceSAS1", "--interact"]
    at_ladder = ["--start", "-288.54,30.2,3.5,270", "--input", "10 .;1 . 0,300;20 .;2 E;600 ."]
    away = ["--start", "-284.0,30.2,3.5,270", "--input", "640 ."]
    host_text, guest_text = session(temp, "host", "guest", [*place, *away], [*place, *at_ladder], 640)
    used = re.search(r"coop host use from=1 key=(\w+) tag=1 used=1", host_text)
    assert used, "the guest's pull of the ladder did not reach the host"
    assert f"coop host ladder key={used[1]} unfolded" in host_text, "the host's ladder did not unfold for the guest's pull"
    assert f"coop guest ladder key={used[1]} unfolded" in guest_text, "the guest's ladder did not unfold on the host's word"
    assert "unfolded by itself" not in guest_text, "the guest unfolded its own ladder"
    host_text, guest_text = session(temp, "host", "guest", [*place, *at_ladder], [*place, *away], 640)
    unfolded = re.search(r"coop host ladder key=(\w+) unfolded", host_text)
    assert unfolded and f"coop guest ladder key={unfolded[1]} unfolded" in guest_text, "the host's pull did not unfold the guest's ladder"
    print("ok    a pull-down ladder is the host's: the guest's pull unfolds it on both machines, and so does the host's")


def lift_shared(temp):
    """Ravens Flat's basement lift (docs/after-finishing/coop.md 12.71): the guest's press of the call button goes to the host,
    which uses it (the doors open and the hall's two zombies come on both machines); the guest's press of the button inside
    waits while the host is still out of the car (a chat line says so) and moves the car once both are in; while it rises
    each machine shows the other player standing on its own copy of the car, not sunk into it or floating above it."""
    place = ["--wog", "M08_RavensFlattoRavensFlatSAS1", "--every", "10", "--object-matrix", "GHE_Asc_Base_Motion_0"]
    guest = ["--start", "128.15,52.2,-9.0,90", "--input",
             "30 .;2 E;330 .;20 D;45 W;30 . 31,0;10 .;34 D;60 .;2 E;700 .;2 E;2200 ."]
    host = ["--start", "129.27,52.3,-9.0,90", "--input", "900 .;70 W;2600 ."]
    sim = ["--coop-sim", "latency_ms=50,jitter_ms=10,loss=0.02,seed=3"]
    cheats = os.environ.get("ZD_CHEATS")
    os.environ["ZD_CHEATS"] = "god"  # (the hall's zombies would kill the idle players)
    try:
        host_text, guest_text = session(temp, "host", "guest", [*place, *host, *sim], [*place, *guest, *sim], 3600)
    finally:
        if cheats is None:
            os.environ.pop("ZD_CHEATS")
        else:
            os.environ["ZD_CHEATS"] = cheats
    assert "coop host use from=1 key=ADD1329D tag=2 used=1" in host_text, "the guest's call of the lift was not used by the host"
    assert "coop guest button key=ADD1329D used found=1" in guest_text, "the guest's call button was not marked used"
    assert "coop host lift waits key=ADD1329B user=1" in host_text, "the inside button did not wait for the host"
    assert "coop host use from=1 key=ADD1329B tag=2 used=1" in host_text, "the guest's second press did not move the car"
    print("ok    the guest calls the lift; its inside press waits for the host, then moves the car")
    for name, text in (("host", host_text), ("guest", guest_text)):
        assert "coop own riding=1 key=ADD1306E" in text, f"the {name} never rode the car"
        frame, car, take, gaps = 0, None, False, []
        for line in text.splitlines():
            m = re.match(r"\s*(\d+)\s+\S+\s+object-state GHE_Asc_Base_Motion_0\.obj .* at [-\d.]+,[-\d.]+,([-\d.]+)", line)
            if m:
                frame, car, take = int(m[1]), float(m[2]), True
                continue
            m = re.search(r"coop shown body slot=1 .* z=([-\d.]+)", line)
            if m and take and car is not None and -8.9 < car < 14.6:
                gaps.append(float(m[1]) - car)
            if m:
                take = False
        assert len(gaps) > 30, f"too few rows of the ride on the {name}: {len(gaps)}"
        assert all(-0.05 < g < 0.3 for g in gaps), f"the {name}'s body of the other player leaves the car: {min(gaps):.3f}..{max(gaps):.3f}: {[round(g, 3) for g in gaps]}"
    print("ok    while the car rises each machine shows the other player standing on its own copy of the car")


def name_tag_places(temp):
    """The name tag stays over the head in any window (docs/after-finishing/coop.md 12.24): the game draws its frame into a 16:9
    viewport of the window (letterboxed or pillarboxed), so the overlay places the tag in that rectangle through the window
    view's camera; at five window sizes (16:9, taller, wider, a laptop's, a laptop's full screen) its place is the game's own
    projection of the point (CAM_View3Dto2D across the viewport), within a pixel and a half."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    # (the guest stands 3.4 m off in the room; the host's view turns right and up across it, so the tag crosses its frame)
    host_text, _ = session(temp, "host", "guest", [*place, "--start", "7,-7,55.5,170", "--every", "10", "--name-tag-places", "--input",
                                                   "150 .;120 . 2,-1;130 ."], [*place, "--start", "4,-5.4,55.5,90", "--input", "400 ."], 400)
    rows = [(m[1], float(m[2]), float(m[3]), float(m[4]), float(m[5])) for m in re.finditer(
        r"name tag \S+ place (\d+x\d+) ours (\S+),(\S+) game (\S+),(\S+)", host_text)]
    sizes = {r[0] for r in rows}
    assert len(sizes) >= 4 and len(rows) >= 20, f"few tag places: {len(rows)} in {sorted(sizes)}"
    worst = max(rows, key=lambda r: math.dist(r[1:3], r[3:5]))
    off = math.dist(worst[1:3], worst[3:5])
    assert off < 1.5, f"the tag is {off:.1f} px off the head in a {worst[0]} window: {worst}"
    print(f"ok    the name tag stays over the head in {len(sizes)} window sizes ({len(rows)} places, at most {off:.2f} px off the game's projection)")


def name_tags(temp):
    """The name tags (docs/after-finishing/coop.md 12.20): the two players start 3 m apart in one room, each machine names the other's body
    by the name its player gave (12.25: the session's names, 'Host' and 'Guest' here; 'Player1' and 'Player2' before them); the guest walks out of the room and the host's tag of it goes as the walls come between,
    while it is still well within the tag's 40 m reach (the zombies' sight ray: no tag through a wall)."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1"]
    host_text, guest_text = session(temp, "host", "guest", [*place, "--start", "7,-7,55.5,-90", "--input", "1050 ."],
                                    # (walked past the door's sight line: the body stands at its true height since T537, its head no
                                    # longer sunk below the doorway's edge; then a step aside along the far wall, out of the doorway's
                                    # line: the walk's own drift left it at that wall anywhere from x 3.1 to 5.7, in sight at the low end)
                                    [*place, "--start", "4,-5.4,55.5,90", "--input", "200 .;600 W;150 D;100 ."], 1050)
    assert "coop name tags: Guest" in host_text, "the host did not name the guest's body by the guest's name"
    assert "coop name tags: Host" in guest_text, "the guest did not name the host's body by the host's name"
    sight = [(int(m[1]), float(m[2])) for m in re.finditer(r"coop name tag of slot 1: seen=(\d) distance=(\S+)", host_text)]
    first = next((i for i, (seen, _) in enumerate(sight) if seen), None)
    assert first is not None, "the host never saw the guest's head"
    hidden = [d for seen, d in sight[first + 1:] if not seen]
    assert hidden and min(hidden) < 30.0, f"the tag did not go behind the walls within its reach: {sight}"
    print(f"ok    each machine names the other's body, and the tag goes when a wall comes between ({min(hidden):.1f} m away, within the 40 m reach)")


def teammate_radar(temp):
    """The guest visits the next subway floor and comes back. Both radars follow."""
    base = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--drc-level", "2,10", "--minimap", "--hud"]
    host, guest = session(
        temp, "host", "guest", [*base, "--start", "7,-7,55.5,-90"],
        [*base, "--start", "4,-5.4,55.5,90", "--teleport", "3,-12.2,-14.278,60.92,180",
         "--teleport", "6,4,-5.4,55.5,90", "--input", "500 ."], 580)
    for trace in (host, guest):
        alphas = re.findall(r"dps_player\.copy = [\d.]+,[\d.]+,([\d.]+)", trace)
        changes = [alpha for i, alpha in enumerate(alphas) if not i or alpha != alphas[i - 1]]
        assert changes[-3:] == ["1", "0.35", "1"], f"expected solid, faded, solid teammate icon: {changes}"
    # The guest turns 90 degrees while changing floors, then turns back.
    headings = [float(x) for x in re.findall(r"dps_player\.copy = [\d.]+,[\d.]+,[\d.]+,([-\d.]+)", host)]
    assert headings and any(math.cos(h - headings[-1]) < 0.4 for h in headings if h != 0), "guest arrow did not turn"
    print("ok    both radars fade teammates on other floors and the guest arrow turns")


@patch.dict(os.environ, ZD_INTEREST_TRACE="1")
def mounted_noise(temp):
    """Guest turret fire must create an audible interest point on the host."""
    base = ["--wog", "M04M05_FrontGatestoFrontGatesSASshelter", "--mounted", "--every", "20"]
    host, guest = session(temp, "host", "guest", [*base, "--start", "2,28,-0.09,180"],
                          [*base, "--start", "0.1,28.27,-0.09,201.36", "--input", "180 .;1 E;60 LMB;100 ."], 400)
    for log in (host, guest):
        assert "interest type 0x110 at -1.323,27.719,-0.088 life 2.00 radius 40.00" in log
    print("ok    guest turret fire alerts the host's AI at the mount")


@patch.dict(os.environ, ZD_INTEREST_TRACE="1")
def dry_click(temp):
    """The last round fires once. The next trigger only clicks on the other machine."""
    place = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--sound"]
    host_text, guest_text = session(
        temp, "host", "guest",
        [*place, "--start", "-12.2,-14.278,60.92,180"],
        [*place, "--start", "4,-5.4,55.5,90", "--give", "WPN_HandGunBrowningMP_Entity,1,0",
         "--input", "150 .;40 RMB;2 RMB+LMB;100 RMB;2 RMB+LMB;100 RMB;50 ."], 550)
    events = re.findall(r"coop body event of=1 event=(1|11) weapon=1 ", host_text)
    assert host_text.count("life 2.00 radius 35.00 path 10.00 priority 0 follow 1") == 1, "expected one audible shot"
    assert events == ["1", "11"], f"expected one shot then a click, got {events}"
    assert host_text.count("coop body impacts of=1 ") == 1, "expected only the live impact"
    for trace in (host_text, guest_text):
        assert trace.count("Wea_HandGun_Shoot_Empty.set") == 1, "expected one empty click"
    print("ok    the guest's last round fires and the empty trigger only clicks")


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
    # During a downswing the FPS clip used to pull the shoulder below the chest.
    heights = []
    for m in re.finditer(r"coop body arms points=\S+ look=\S+ shoulders=(\S+) elbows=\S+ hands=(\S+) facing=\S+ chest=(\S+)", guest_text):
        shoulders, hands, chest = [[float(x) for x in group.split(",")] for group in m.groups()]
        if hands[2] < chest[2]:
            heights.extend((shoulders[2] - chest[2], shoulders[5] - chest[2]))
    assert heights, "no replicated bat downswing"
    assert min(heights) > 0.10, f"shoulder dropped to {min(heights):.3f} m above the chest during a swing"
    print("ok    the other player's weapon is in its hand (pistol, bat), aimed and waiting, its shot heard and shown")


def beach_footing(temp):
    """Drop onto Tower Beach, walk downhill, stop, and climb back up."""
    place = ["--wog", "M10_TowerBeachtoTowerSAS1", "--profile", "rebirth"]
    host, _ = session(
        temp, "host", "guest", [*place, "--start", "-206,-110,-20.3,90", "--input", "700 ."],
        [*place, "--start", "-206,-108,-16.3,270", "--input", "130 .;220 W;100 .;160 S+LShift;90 ."], 700)
    rows = []
    root = None
    for line in host.splitlines():
        if line.startswith("coop shown body slot=1 "):
            root = float(line.split(" z=")[1].split()[0])
        if root is not None and line.startswith("coop body stride speed="):
            feet = tuple(map(float, line.split(" feet=")[1].split()[0].split(",")))
            rows.append((root, feet, float(line.split("speed=")[1].split()[0])))
    assert rows and max(z for z, _, _ in rows) - min(z for z, _, _ in rows) > 3, "missed the drop"
    for z, feet, _ in rows:
        assert all(-0.25 < feet[i] - z < 0.78 for i in (2, 5)), f"ankles out of reach at {z}: {feet}"
    moving = [z for z, _, speed in rows if speed > 1]
    assert moving and max(moving) - min(moving) > 0.45, "did not traverse the slope"
    # Check a settled stance on uneven ground using actual ankle bones.
    for i in range(5, len(rows)):
        stance = rows[i-5:i]
        if any(speed or abs(f[2] - f[5]) < 0.015 for _, f, speed in stance):
            continue
        if all(max(axis) - min(axis) < 0.015 for axis in zip(*(f for _, f, _ in stance))):
            break
    else:
        raise AssertionError("no stable split-height stance on the beach")
    print("ok    ankles stayed below the hips during the drop and planted separately on Tower Beach")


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
        m = re.search(r"coop body stride speed=(\S+) blend=(\S+) phase=(\S+) at=(\S+),(\S+) left=\S+ right=\S+ feet=(\S+) stance=(\d)(\d) steps=(\d+) run=(\S+) sprint=(\S+)", line)
        if m:
            f = [float(v) for v in m[6].split(",")]
            rows.append((float(m[1]), float(m[2]), (f[:3], f[3:]), (int(m[7]), int(m[8])), int(m[9]), float(m[10]), float(m[3]),
                         (float(m[4]), float(m[5])), float(m[11])))
    assert len(rows) >= 60, f"too few samples: {len(rows)}"
    assert any(r[8] > 0.85 and r[0] > 4.3 for r in rows), "sprint pose never blended in at speed"
    assert any(r[8] < 0.05 and r[5] > 0.8 and 2.6 < r[0] < 3.6 for r in rows), "sprint pose leaked into the jog"
    assert rows[-1][8] < 0.05, "sprint pose persisted after stopping"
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


def armed_shove_shown(temp):
    """Both peers draw a gun and shove twice without dropping shoulder IK."""
    def player(at, weapon):
        return ["--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--start", at,
                "--give", weapon, "--input", "130 .;5 LMB;110 .;5 LMB;120 ."]

    logs = session(temp, "host", "guest", player("-58.6,-2.37,57.913,0", "WPN_UMP45_Entity,12,200"),
                   player("-61,-1.4,57.913,0", "WPN_Remington770_Entity,5,20"), 370)
    for log in logs:
        draw = re.findall(r"coop body arm IK action=30 blend=([\d.]+)", log)
        assert len(draw) >= 10 and float(draw[-1]) > 0.95, "arm IK missing during draw"
        pushes = re.split(r"coop body event of=\d+ event=3 weapon=\d+ argument=46", log)[1:]
        assert len(pushes) == 2, "missing armed shove"
        for push in pushes:
            weights = re.findall(r"coop body arm IK action=46 blend=([\d.]+)", push)
            assert len(weights) >= 10 and min(map(float, weights)) > 0.95, "arm IK dropped during shove"
    print("ok    shoulder IK during gun draws and armed shoves")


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
    before = host_text[:host_text.index("coop body scan")]
    holster = re.findall(r"coop body holster action=49 weapon=1 ratio=(\S+)", before)
    assert holster and max(map(float, holster)) > 0.8, "weapon holster cut short before scanner"
    heights = [(float(t), float(z)) for t, z in re.findall(
        r"coop body holster action=49 weapon=1 ratio=(\S+) height=(\S+)", before)]
    assert heights and any(0.45 <= t <= 0.7 and z < heights[0][1] - 0.15 for t, z in heights), "gun stayed high until the last frames"
    after = host_text[host_text.rindex("coop body scan angle="):]
    away = re.findall(r"coop body pad away action=352 linked=1 ratio=(\S+)", after)
    assert away and max(map(float, away)) > 0.8, "scanner detached before put-away finished"
    assert "coop body weapon type=1 " not in after[:after.rindex("coop body pad away")]
    assert "coop body weapon type=1 action=30 " in after[after.rindex("coop body pad away"):], "missing redraw"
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
    with tempfile.TemporaryDirectory(prefix="zd-coop-pass-") as temp:
        players_pass(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-crouch-") as temp:
        crouch_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-chute-") as temp:
        chute_all(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-door-") as temp:
        door_world(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-use-") as temp:
        door_use(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-exec-") as temp:
        exec_replay(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-target-") as temp:
        zombie_target(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-switch-") as temp:
        zombie_switch(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-finish-") as temp:
        finish_guest(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-stomp-") as temp:
        finish_stomp(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-crawler-grab-") as temp:
        crawler_grab_guest(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-passage-") as temp:
        passage_grabs(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-cancel-") as temp:
        reload_cancel(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-reload-") as temp:
        shotgun_reload(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-benelli-") as temp:
        benelli_reload(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-barrels-") as temp:
        double_barrel_reload(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-vault-") as temp:
        vault_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-ladder-") as temp:
        ladder_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-bar-") as temp:
        bar_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-planks-") as temp:
        plank_audio(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-water-") as temp:
        deep_water_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-radio-") as temp:
        radio_jammer(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-jammer-") as temp:
        jammer_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-explosion-") as temp:
        explosion_shared(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-fire-") as temp:
        zombie_fire_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-throw-") as temp:
        throw_shared(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-impulse-") as temp:
        ragdoll_impulse(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-ragdoll-") as temp:
        ragdoll_gore_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-hurt-") as temp:
        zombie_hurts(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-area-") as temp:
        area_follow(Path(temp))
        guest_travel(Path(temp))
        raven_chute(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-rebirth-") as temp:
        guest_rebirth(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-sync-") as temp:
        zombie_sync(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-pause-") as temp:
        pause_and_focus(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-hostdeath-") as temp:
        host_death(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-c4-") as temp:
        c4_wall(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-approach-") as temp:
        tower_beach_approach(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-helicopter-") as temp:
        tower_helicopter_rebirth(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-weapon-") as temp:
        weapon_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-click-") as temp:
        dry_click(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-turret-") as temp:
        mounted_noise(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-radar-") as temp:
        teammate_radar(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-aim-") as temp:
        aim_arms(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-ladder-") as temp:
        ladder_shared(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-lift-") as temp:
        lift_shared(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-tags-") as temp:
        name_tags(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-tagplaces-") as temp:
        name_tag_places(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-") as temp:
        scanner_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-scanner-live-") as temp:
        scanner_live(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-gait-") as temp:
        gait(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-beach-") as temp:
        beach_footing(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-sounds-") as temp:
        player_sounds(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-shove-") as temp:
        shove_shown(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-armed-shove-") as temp:
        armed_shove_shown(Path(temp))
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
    with tempfile.TemporaryDirectory(prefix="zd-coop-chat-") as temp:
        chat(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-pauses-") as temp:
        pause_all(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-three-") as temp:
        three_players(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-claim-") as temp:
        pickup_claim(Path(temp))
    with tempfile.TemporaryDirectory(prefix="zd-coop-first-") as temp:
        pickup_first(Path(temp))


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
