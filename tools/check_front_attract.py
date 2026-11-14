#!/usr/bin/env python3
"""The start screen's idle movie (OT-1193; docs/gameplay/flow/front_end.md 1.1, docs/formats/video.md).

Leave the start screen alone and, once the menu's idle time (+0x238, 0x101AE920) reaches 30 s, the menu posts event
0x1D: state 6 (0x101A7800) switches the start screen's music off and plays the universe's m_LoadingCine
(CineEVT_BK_Loading: Cine_Loading.PC.bik, 842 frames at 30 fps, full screen). Any pad button (Start, A, B, X, Y) or any
key of the keyboard table (0x101A7690), or the film's end, posts 0x1E: back to the start screen (0x101A7890: music on),
whose entry (0x101AEB30) clears the idle time. The idle time only grows (the codes none, back, the arrows and sticks,
Delete and pad X); a moved pointer gives no code, so it doesn't reset it, and only leaving and re-entering the
start screen does (Return to the top menu and back with Escape).

Each run plays the live front end offscreen at 10 frames a second (ZOMBI --front-end-play-dt 0.1: 300 frames are the
30 s) and reads the lines it prints: the menu's notes, the FIRe events (displayStartScreenEvent: "1" shows the
prompt, "0" hides it), the loading videos and the sounds the gamecode starts:
  - untouched: the movie begins at 30 s on the start screen (the prompt hidden, its video on screen), runs the film's
    length (28.07 s) and ends by itself a few frames after the video goes: the prompt shows again and the menu music
    (the gamecode's start-screen loop, stopped when the movie began) starts again;
  - a pointer moved, arrows and Delete pressed at 20 s: the movie begins at the same frame (they don't reset it);
  - a key during the movie ends it (the prompt back at once, the video gone) and the idle time starts again, so
    the next movie begins 30 s after;
  - Return, Escape (slot 0 of the keyboard table) or a click during the movie end it the same way and do not start
    the game (the press went to the movie);
  - so does each pad button the state reads (Start, A, B, X, Y);
  - Return at 20 s and Escape three seconds later: the top menu and back to the start screen restart the idle time.
Uses the installed data and isolated temporary saves."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import ZOMBI

DT = 0.1                 # --front-end-play-dt: 300 frames are the 30 s
SECOND = round(1 / DT)   # frames
BEGIN = re.compile(r"^front-end-play frame (\d+) flow menu: the start screen's idle movie begins \(idle ([0-9.]+) s\)$", re.M)
END = re.compile(r"^front-end-play frame (\d+) flow menu: the start screen's idle movie ends$", re.M)
PROMPT = re.compile(r"^front-end-play frame (\d+) fire 8 displayStartScreenEvent \|(\d)", re.M)
VIDEOS = re.compile(r"^front-end-play frame (\d+) videos (\d+)$", re.M)
MUSIC = re.compile(r"^front-end-play frame (\d+) sound Mus_Gen_Menu_Screen_Start", re.M)
STATE = re.compile(r"^front-end-play frame (\d+) state (0x[0-9a-f]+)", re.M)


def run(folder, script):
    folder.mkdir(parents=True, exist_ok=True)
    result = subprocess.run(
        [str(ZOMBI), "--data", str(DATA), "--front-end-play", script, "--front-end-play-dt", str(DT),
         "--front-end-play-fire", "--front-end-play-flow", "--front-end-play-sounds",
         "--screenshot", str(folder / "end.png"), "--size", "320x180"],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def frames(pattern, text):
    return [int(m[1]) for m in pattern.finditer(text)]


def prompt_shown(text):
    """The frames at which the start screen's prompt is shown ("1") and hidden ("0")."""
    shown = [int(m[1]) for m in PROMPT.finditer(text) if m[2] == "1"]
    hidden = [int(m[1]) for m in PROMPT.finditer(text) if m[2] == "0"]
    return shown, hidden


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-front-attract-") as scratch:
        root = Path(scratch)
        sys.exit(check(root))


def check(root):
    # 1. Untouched
    plain = run(root / "plain", "1000 .")
    shown, hidden = prompt_shown(plain)
    begins, ends = frames(BEGIN, plain), frames(END, plain)
    assert shown and begins and ends, f"untouched: prompt {shown}, begins {begins}, ends {ends}"
    start = shown[0]
    begin, end = begins[0], ends[0]
    idle = float(BEGIN.search(plain)[2])
    assert 30.0 <= idle < 30.0 + DT + 1e-3, f"the idle time at the movie's start: {idle}"
    assert abs((begin - start) - 30 * SECOND) <= 3, f"the movie began {begin - start} frames after the prompt"
    assert hidden and begin <= hidden[0] <= begin + 2, f"the prompt hidden at {hidden}, the movie at {begin}"
    video = [m for m in VIDEOS.finditer(plain) if int(m[1]) >= begin]
    assert video and video[0][2] == "1" and int(video[0][1]) <= begin + 5, "the video's first frame"
    assert any(int(m[1]) > begin and m[2] == "0" for m in VIDEOS.finditer(plain)), "the video went"
    length = (end - begin) / SECOND
    assert 27 <= length <= 31, f"the movie ran {length} s"
    assert len(shown) >= 2 and end <= shown[1] <= end + 2, f"the prompt back at {shown}, the movie's end at {end}"
    music = frames(MUSIC, plain)
    assert len(music) >= 2 and music[1] >= end - 1, f"the menu music at {music} (twice: at the start and after the movie)"
    print(f"ok  untouched: the prompt at frame {start}, the movie at {begin} (idle {idle:.2f} s), the film "
          f"{length:.1f} s, the prompt and the music back at frame {end}")

    # 2. A moved pointer and arrows don't reset the idle time
    moved = run(root / "moved", "200 .;1 Down;20 . pointer=0.3,0.4;1 Delete;1 Up;30 5,5 pointer=0.6,0.6;1 Left;600 .")
    assert frames(BEGIN, moved)[:1] == [begin], f"moved: the movie at {frames(BEGIN, moved)[:1]}, untouched {begin}"
    print(f"ok  a pointer moved and the arrows pressed: the movie still begins at frame {begin}")

    # 3. A key during the movie ends it; the idle time starts again
    keyed = run(root / "keyed", f"{begin + 50} .;1 K;1000 .")
    kbegins, kends = frames(BEGIN, keyed), frames(END, keyed)
    assert kbegins[0] == begin and kends and begin + 50 < kends[0] <= begin + 54, f"a key: {kbegins}, {kends}"
    kshown, _ = prompt_shown(keyed)
    assert len(kshown) >= 2 and kshown[1] <= kends[0] + 2, f"a key: the prompt back at {kshown}"
    assert len(kbegins) >= 2 and abs(kbegins[1] - kends[0] - 30 * SECOND) <= 3, f"a key: the second movie at {kbegins}"
    assert any(int(m[1]) >= kends[0] and m[2] == "0" for m in VIDEOS.finditer(keyed)) and \
        not any(m[2] == "1" and kends[0] < int(m[1]) < kbegins[1] for m in VIDEOS.finditer(keyed)), "a key: the video"
    print(f"ok  a key at frame {begin + 50} ends the movie at frame {kends[0]}; the next one begins {kbegins[1] - kends[0]} "
          f"frames later")

    # 4. Return, Escape (slot 0 of the keyboard table) and a click during the movie end it and don't start the game
    for press in ("Enter", "Esc", "LMB"):
        entered = run(root / f"press_{press}", f"{begin + 50} .;1 {press};800 .")
        eends = frames(END, entered)
        assert eends and begin + 50 < eends[0] <= begin + 54, f"{press}: {eends}"
        states = [m[2] for m in STATE.finditer(entered)]
        assert "0xe" not in states and "0x14" not in states, f"{press} started the game: {states}"
        assert len(frames(BEGIN, entered)) >= 2, f"{press}: the idle time didn't start again"
    print("ok  Return, Escape and a click during the movie end it (frame +2) and are not the game's start")

    # 5. Each pad button the state reads (Start, A, B, X, Y) during the movie
    for button in ("start", "a", "b", "x", "y"):
        padded = run(root / f"pad_{button}", f"{begin + 50} .;1 pad:{button};400 .")
        pends = frames(END, padded)
        assert pends and begin + 50 < pends[0] <= begin + 54, f"pad {button}: {pends}"
        assert frames(BEGIN, padded)[1] - pends[0] >= 29 * SECOND, f"pad {button}: {frames(BEGIN, padded)}"
    print("ok  pad Start, A, B, X and Y during the movie end it")

    # 6. Return to the top menu and Escape back restart the idle time
    back = run(root / "back", "200 .;1 Enter;30 .;1 Esc;1000 .")
    shown, _ = prompt_shown(back)
    bbegins = frames(BEGIN, back)
    assert len(shown) >= 2 and bbegins, f"back: {shown}, {bbegins}"
    assert abs((bbegins[0] - shown[1]) - 30 * SECOND) <= 3, f"back: the movie {bbegins[0] - shown[1]} frames after the return"
    print(f"ok  Return and Escape restart the idle time: the movie begins {bbegins[0] - shown[1]} frames after the return")
    return 0


if __name__ == "__main__":
    main()
