"""Where the checks find the game's executable (docs/engine.md, The ZOMBI app).

ZD_ZOMBI selects it (tools/regress.sh sets it from ZD_BIN, so an agent's build directory works);
by default it is the main build's engine/build/ZOMBI.app. ZOMBI runs the window's offscreen paths
(`--front-end-play`, `--screenshot`...); HEADLESS starts a headless mode command line, which the
Data directory and the options follow.
"""

import os
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
HEADLESS = [str(ZOMBI), "--headless"]
