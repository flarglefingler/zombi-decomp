#!/usr/bin/env python3
"""Which device's glyphs the movies draw (docs/player.md, The pad; docs/formats/fire.md 6; docs/deviations.md T356).

The HUD's and the menus' buttons are drawn for the platform that `0x101990B0` sends to the ten FIRe players
(`setInitalizeEvent(platform, "0")`): 0 the keyboard's keys, else the pad's buttons. The menu's controller sends it as
the start screen is entered (before the prompt "Press <8> to start") and every frame; the game's controller sends it
with each update. A prompt reads the platform when it is shown, so a change reaches the prompts shown after it.

What the retail game does (the maintainer's observations): a pad plugged in and untouched has the start screen say "Press A",
with no pad it says Enter; after the keyboard has been used the prompts show the keyboard's keys, and the first prompt
shown after the pad was used shows the pad's button. [I] (T356): the rule is "the last device used"; no code of the exe
or the DLL that does it was found.

Each run uses the installed data and isolated temporary saves:
  1. the start screen: no pad (platform 0), a pad untouched (1), both sent before the prompt shows;
  2. a key or a mouse move while a pad is connected (0), a stick or a button after it (1), a pad unplugged (0) and
     plugged in again (1); a window that isn't the active one counts for nothing;
  3. a door prompt in play: the keyboard first (0), the stick, then the keyboard again, each prompt shown with the
     platform of the last device used before it."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import ZOMBI

SEND = re.compile(r"^front-end-play frame (\d+) fire (\d) setInitalizeEvent \|(\d+) \|0", re.M)
PROMPT = re.compile(r"^front-end-play frame (\d+) fire 8 displayStartScreenEvent \|1", re.M)
HUD = re.compile(r"^\s*(\d+)\s+[0-9.]+ hud 4 (setInitalizeEvent|displayActiveTextEvent)\(\"(\d)\"", re.M)


def env(folder):
    folder.mkdir(parents=True, exist_ok=True)
    return {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")}


def front_end(folder, script):
    result = subprocess.run(
        [str(ZOMBI), "--data", str(DATA), "--front-end-play", script, "--front-end-play-fire",
         "--screenshot", str(folder / "end.png"), "--size", "320x180"],
        cwd=ROOT, env=env(folder), text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def platforms(text):
    """The platform sent to player 8 (the menu's movie), as (frame, platform), each change once."""
    return [(int(m[1]), int(m[3])) for m in SEND.finditer(text) if m[2] == "8"]


def at_frame(sent, frame):
    """The platform in force at a frame: the last one sent at or before it."""
    value = None
    for f, p in sent:
        if f <= frame:
            value = p
    return value


def check_start_screen(root):
    plain = front_end(root / "nopad", "60 .")
    prompt = int(PROMPT.search(plain)[1])
    sent = platforms(plain)
    assert sent and sent[0][1] == 0 and sent[0][0] <= prompt, f"no pad: {sent}, the prompt at {prompt}"
    print(f"ok  no pad: platform 0 (the keyboard's keys) sent at frame {sent[0][0]}, the prompt at frame {prompt}")

    padded = front_end(root / "pad", "120 pad:on")
    prompt = int(PROMPT.search(padded)[1])
    sent = platforms(padded)
    assert sent == [(prompt, 1)], f"a pad untouched: {sent}, the prompt at {prompt}"
    assert len(SEND.findall(padded)) == 10, "the platform goes to all ten players"
    print(f"ok  a pad connected and untouched: platform 1 (the pad's buttons) at frame {prompt}, with the prompt")


def check_switching(root):
    # each step is one frame (the names after "pad:on" are the frame's input)
    script = ("60 pad:on;1 pad:on Down;40 pad:on;"             # frame 61: a key
              "1 pad:on pad:ly=20000;40 pad:on;"              # 102: the left stick out of its dead zone
              "1 pad:on 4,4;40 pad:on;"                       # 143: the mouse moved
              "1 pad:on pad:b;40 pad:on;"                     # 184: a pad button
              "1 pad:on pad:lt=200;40 pad:on;"                # 225: a trigger past its threshold (the pad already)
              "1 pad:on Down;40 pad:on;"                      # 266: a key
              "1 pad:on pad:rx=2000;40 pad:on;"               # 307: the right stick inside its dead zone: nothing
              "1 pad:on pad:rx=9000;40 pad:on;"               # 348: outside it
              "40 .;1 pad:on;40 pad:on;"                      # 389: unplugged; 429: plugged in again
              "1 pad:on Down;1 pad:on unfocused pad:a;40 pad:on;"  # 470: a key; 471: a button in a window not active
              "1 pad:on pad:ly=20000;40 pad:on")              # 512: the stick
    text = front_end(root / "switch", script)
    sent = platforms(text)
    prompt = int(PROMPT.search(text)[1])
    expected = [(prompt, 1), (61, 0), (102, 1), (143, 0), (184, 1), (266, 0), (348, 1), (389, 0), (429, 1), (470, 0), (512, 1)]
    assert sent == expected, f"switching: {sent}"
    print("ok  with a pad connected: a key 0, the stick 1, a mouse move 0, a pad button 1, a key 0, a stick 1, "
          "unplugged 0, plugged in 1, a key 0, the stick 1")
    print("ok  a trigger past its threshold (the pad already), a stick inside its dead zone (the keyboard's) and a "
          "button pressed in a window that isn't the active one change nothing")


def check_door(root):
    # the safehouse's door at its prompt: no pad and the keyboard, then a stick away from the door and back, then
    # the keyboard away and back (a pad connected but untouched)
    script = ("20 .;1 Z;30 .;120 pad:ly=-32767;60 pad:on;120 pad:ly=32767;60 pad:on;"
              "120 pad:on S;120 pad:on W;60 pad:on")
    folder = root / "door"
    result = subprocess.run(
        [str(ZOMBI), "--headless", str(DATA), "--wog", "M01M02_SafeHouseRoomSASS", "--start", "-77.5,11.156,57.922,0",
         "--input", script, "--every", "60", "--hud"],
        cwd=ROOT, env=env(folder), text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    platform = None
    shown = []
    for m in HUD.finditer(result.stdout):
        if m[2] == "setInitalizeEvent":
            platform = int(m[3])
        elif m[3] == "1":
            shown.append((int(m[1]), platform))
    assert [p for _, p in shown] == [0, 1, 0, 0], f"the door prompt's platforms: {shown}"
    print("ok  the door prompt: the keyboard's key first (platform 0); shown again after the stick (1, the pad's A);"
          " after the keyboard (0, E)")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-glyph-device-") as scratch:
        root = Path(scratch)
        check_start_screen(root)
        check_switching(root)
        check_door(root)


if __name__ == "__main__":
    main()
