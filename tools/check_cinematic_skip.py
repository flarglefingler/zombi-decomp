#!/usr/bin/env python3
"""The game manager's skip of the current cinematic (0x10289910, PlayerManager::cinematicSkipUpdate).

The Tower's final film (CineEVT_Outro_EvacFinal, m_UserCanSkip 1, the player manager's current cinematic) is
applied at 1 s as check_ending.py does, and runs about 41 s (its stop trigger saves the profile as finished,
"ending: profile marked game over", after frame 1500). While it is the current cinematic a press of any key
starts the skip prompt (the skip button, FIRe's player 9 DisplaySkipButtonEvent "1", "4"); a skip key (Enter,
Escape) pressed 0.2 s or more after it cancels the event (0x10289730 -> its exit 0x1014E330: the track stopped,
the stop trigger run), which ends the film at once:
  - no press: the film runs out (saved after frame 1500);
  - one Enter: the button is shown (once) and the film runs out as before;
  - an Enter, then another half a second later: the film is cancelled (saved within a second of the second press)
    and the button was shown by the first;
  - a letter key then Enter: any key starts the prompt, the Enter then cancels;
  - two letter keys: only the skip keys count after the first press, so nothing is cancelled.
Isolated save folders; nothing is written into the repository."""
from pathlib import Path
import re
import sys
import tempfile

from check_saves import run

STATE = ("--wog", "M17_TowerCastleInteriortoTowerEXT", "--start", "-238.28,-49.87,-20,90",
         "--obj-apply", "CineEVT_Outro_EvacFinal,1,1", "--mdf-active", "CineEVT_Outro_EvacFinal,69,0,1,1", "--flow")
SAVED = re.compile(r"^\s*(\d+) flow ending: profile marked game over", re.M)
BUTTON = re.compile(r"^\s*(\d+) flow loading: the skip button shown", re.M)


def play(folder, name, input_script, frames=2500):
    log = run(folder / name, *STATE, "--input", f"{input_script};{frames} .")
    saved = SAVED.search(log)
    return (int(saved[1]) if saved else None), [int(m[1]) for m in BUTTON.finditer(log)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-cine-skip-") as scratch:
        root = Path(scratch)
        plain, buttons = play(root, "plain", "1 .", 4000)
        assert plain and plain > 1500 and not buttons, f"the film without a press: saved {plain}, buttons {buttons}"
        once, buttons = play(root, "once", "300 .;1 Enter", 4000)
        assert once and once > 1500 and len(buttons) == 1, f"one Enter: saved {once}, buttons {buttons}"
        twice, buttons = play(root, "twice", "300 .;1 Enter;30 .;1 Enter", 1000)
        assert twice and twice < 500 and len(buttons) == 1, f"two Enters: saved {twice}, buttons {buttons}"
        mixed, buttons = play(root, "mixed", "300 .;1 K;30 .;1 Enter", 1000)
        assert mixed and mixed < 500 and len(buttons) == 1, f"a key then Enter: saved {mixed}, buttons {buttons}"
        keys, buttons = play(root, "keys", "300 .;1 K;30 .;1 L", 4000)
        assert keys and keys > 1500 and len(buttons) == 1, f"two letter keys: saved {keys}, buttons {buttons}"
    print(f"ok  the film runs out at frame {plain}; one Enter only shows the skip button; a second Enter 0.5 s later "
          f"cancels it (saved at {twice}, {mixed} after a letter first); two letter keys don't (saved at {keys})")


if __name__ == "__main__":
    sys.exit(main())
