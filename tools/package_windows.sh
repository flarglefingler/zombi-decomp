#!/bin/bash
# Packages the Windows build for a person who only runs it (docs/after-finishing/windows-linux-port.md, section 5.0):
# a zip with ZOMBI.exe, rabbids.dll, FFmpeg's three DLLs, the shader folder, the licence notices and a four-line
# README-WINDOWS.txt. No game data goes in (the zip is checked for it), and no tool. libgcc, libstdc++ and winpthreads are
# linked into the exe, so the person installs nothing (the exe imports only Windows' own DLLs, the UCRT and FFmpeg's).
#
#   tools/package_windows.sh                    from engine/build-win, to out/windows-package/ZOMBI-<commit>-windows-x64.zip
#   tools/package_windows.sh --build DIR        another mingw-w64 x86-64 build folder (the one cmake made with
#                                               engine/cmake/mingw-w64-x86_64.cmake)
#   tools/package_windows.sh --out DIR          another output folder (outside the repository: the zip is never committed)
#   tools/package_windows.sh --strip PROGRAM    another strip (default the build's CMAKE_STRIP)
#
# Ours, not the original's. Unverified: the zip was made on this Mac and never opened on Windows.
set -euo pipefail

cd "$(dirname "$0")/.."
ROOT=$PWD
BUILD=engine/build-win
OUT=out/windows-package
STRIP=""

while [[ $# -gt 0 ]]; do
  case $1 in
    --build) BUILD=$2; shift ;;
    --out) OUT=$2; shift ;;
    --strip) STRIP=$2; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
  shift
done

APP=$BUILD/app
for f in ZOMBI.exe rabbids.dll avcodec-63.dll avformat-63.dll avutil-61.dll; do
  [[ -f $APP/$f ]] || { echo "missing $APP/$f: build first (cmake -S engine -B $BUILD -G Ninja -DCMAKE_TOOLCHAIN_FILE=\$PWD/engine/cmake/mingw-w64-x86_64.cmake && ninja -C $BUILD)" >&2; exit 1; }
done

# The strip the build was configured with (CMAKE_STRIP of the cache), else the x86-64 mingw one
if [[ -z $STRIP ]]; then
  STRIP=$(sed -n 's/^CMAKE_STRIP:FILEPATH=//p' "$BUILD/CMakeCache.txt" | head -1)
  [[ -n $STRIP ]] || STRIP=x86_64-w64-mingw32-strip
fi
command -v "$STRIP" > /dev/null || { echo "no strip found ($STRIP): pass --strip" >&2; exit 1; }
command -v zip > /dev/null || { echo "zip is not installed" >&2; exit 1; }

# The build this is: the commit's short hash, with -dirty when the tree has changes
COMMIT=$(git rev-parse --short HEAD)
if [[ -n $(git status --porcelain --untracked-files=no) ]]; then COMMIT=$COMMIT-dirty; fi

NAME=ZOMBI-$COMMIT-windows-x64
STAGE=$OUT/$NAME
rm -rf "$STAGE" "$OUT/$NAME.zip"
mkdir -p "$STAGE"

# The program, its gamecode library and FFmpeg's libraries, without the debug information (the unstripped files are hundreds
# of megabytes)
for f in ZOMBI.exe rabbids.dll avcodec-63.dll avformat-63.dll avutil-61.dll; do
  cp "$APP/$f" "$STAGE/$f"
  "$STRIP" --strip-unneeded "$STAGE/$f"
done

# The shader folder the program reads beside itself, and not the game's Data that `ninja zombi_data` may have linked in it
mkdir -p "$STAGE/resources"
rsync -a --exclude=Data "$APP/resources/" "$STAGE/resources/"

cp THIRD_PARTY_NOTICES.md "$STAGE/THIRD_PARTY_NOTICES.md"

# The README: four lines, the commit stamped in the first; CRLF so that Notepad shows the lines
{
  printf 'ZOMBI %s\n' "$COMMIT"
  printf 'To play: put the "Data" folder from your legally obtained copy of the game into the same folder as this file and the exe, then run the exe.\n'
  printf '\n'
  printf 'If you get a SmartScreen warning, ignore it; this isn'"'"'t malicious.\n'
  printf '\n'
  printf 'Logs are written to %%APPDATA%%\\zdecomp\\logs.\n'
} | sed 's/$/\r/' > "$STAGE/README-WINDOWS.txt"

# Nothing of the game goes into the zip: no Data folder, no archive
if find "$STAGE" \( -iname Data -o -iname '*.bfz' -o -iname '*.big' -o -iname '*.bik' \) | grep -q .; then
  echo "the package holds game data: stopped" >&2
  exit 1
fi

(cd "$OUT" && zip -q -r -9 -X "$NAME.zip" "$NAME")
echo "$OUT/$NAME.zip: $(du -h "$OUT/$NAME.zip" | cut -f1), build $COMMIT"
unzip -l "$OUT/$NAME.zip" | tail -n +4
