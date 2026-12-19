#!/bin/bash
# Run on macOS with a built app and a new output directory.
# tools/package_coop_macos.sh engine/build/ZOMBI.app out/coop/BUILD/macOS
set -euo pipefail
app=${1:?Supply the path to ZOMBI.app}
dest=${2:?Supply a new output directory}
root=$(cd "$(dirname "$0")/.." && pwd)
test -x "$app/Contents/MacOS/ZOMBI"
header=$(cd "$(dirname "$app")" && pwd)/coop_generated/coop_build.h
test -f "$header"
mkdir -p "$(dirname "$dest")"
mkdir "$dest"
rsync -a --exclude=Data/ --exclude=Data "$app/" "$dest/ZOMBI.app/"
cp "$root/docs/after-finishing/coop/README.md" "$root/THIRD_PARTY_NOTICES.md" "$dest/"
cd "$dest"
# Refuse embedded game archives and links back to the developer's files.
if [[ -n $(find . \( -iname Data -o -iname '*.bfz' -o -iname '*.big' -o -iname '*.bik' -o -type l \) -print) ]]; then
    echo 'Found game data or a symlink in the app. Stopping.' >&2
    exit 1
fi
codesign --force --deep --sign - ZOMBI.app
codesign --verify --deep --strict ZOMBI.app
id=$(sed -nE 's/.*0x([a-f0-9]+)ULL/\1/p' "$header" | tr a-f A-F)
test -n "$id"
archive="../ZOMBI-coop-$id-macOS.zip"
test ! -e "$archive"
zip -q -9 -X -r "$archive" ZOMBI.app README.md THIRD_PARTY_NOTICES.md
unzip -tq "$archive"
