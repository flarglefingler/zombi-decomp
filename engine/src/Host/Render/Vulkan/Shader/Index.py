"""Hash each packaged shader and its finishing record for the library manifest."""
import hashlib
from pathlib import Path
import sys

with Path(sys.argv[1]).open("w", encoding="ascii", newline="\n") as index:
    for path in map(Path, sys.argv[2:]):
        index.write(f"{hashlib.sha256(path.read_bytes()).hexdigest()} {path.name}\n")
