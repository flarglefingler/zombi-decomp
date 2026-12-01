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


def main():
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-coop-world-") as temp:
        temp = Path(temp)
        for name in ("host", "guest"):
            (temp / name).mkdir()
        host_text, guest_text = session(temp, "host", "guest", ["--wog", WOG, *SHOVE_START],
                                        ["--wog", WOG, *SHOVE_START, "--input", "122 .;5 LMB;300 ."], 430)
    hits = re.findall(r"coop guest hit sent key=(\w+) type=(\S+) damage=(\S+)", guest_text)
    assert hits, "the guest's shove never reached the zombie it was sent to:\n" + guest_text[-800:]
    received = re.findall(r"coop host hit from=1 key=(\w+) type=(\S+) damage=(\S+) delivered=(\d)", host_text)
    assert received and all(r[3] == "1" for r in received), f"the host did not deliver the hit: {received}"
    assert [h[0] for h in hits][0] == received[0][0] and hits[0][1] == received[0][1], "the host got another hit"
    print("ok    the guest's hit on a zombie goes to the host, which delivers it as a hit of the guest's body")

    # the zombie reacts on the host (its action changes just after the hit), and the guest shows that reaction
    key = hits[0][0]
    host_actions = [(int(m[1]), int(m[2])) for m in re.finditer(r"coop host zombie t=(\d+) key=%s n=0 .* action=(-?\d+)" % key, host_text)]
    guest_actions = [(float(m[1]), int(m[2])) for m in re.finditer(r"coop guest zombie tick=\d+ shown=(\S+) key=%s n=0 .* action=(-?\d+)" % key, guest_text)]
    assert host_actions and guest_actions, "no states of the hit zombie"
    assert len({a for _, a in host_actions}) > 1, "the zombie never changed its action on the host"
    shown = {a for _, a in guest_actions}
    assert len(shown) > 1 and shown <= {a for _, a in host_actions}, "the guest shows other actions than the host's"
    print("ok    the zombie reacts on the host and the guest shows the host's reaction")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
