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
#   tools/package_windows.sh --no-wine          skip the Wine smoke step
#   tools/package_windows.sh --wine PROGRAM     another wine (default CrossOver's), --bottle NAME another bottle (default Gaming)
#
# Two checks run on every package, and a failed one stops the packaging (docs/after-finishing/windows-linux-port.md, 5.0):
#   the imports: every DLL any .exe or .dll in the zip imports (objdump -p) must be a Windows system or UCRT DLL on the
#                allow-list below, or be in the zip. A missing one is what made the first package exit 53 under Wine
#                (libwinpthread-1.dll, which avutil-61.dll imported); a Windows PC shows "was not found" for the same thing;
#   the Wine smoke: when CrossOver's wine exists, the unpacked zip is started under it (ZOMBI.exe --list-switches must exit 0
#                and print the switch list; a start with no Data must not die on loading). Skipped, with a message, otherwise.
#
# Ours, not the original's. Unverified: the zip was made on a Mac and never opened on Windows.
set -euo pipefail

cd "$(dirname "$0")/.."
ROOT=$PWD
BUILD=engine/build-win
OUT=out/windows-package
STRIP=""
WINE=/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine
BOTTLE=Gaming
USE_WINE=1

while [[ $# -gt 0 ]]; do
  case $1 in
    --build) BUILD=$2; shift ;;
    --out) OUT=$2; shift ;;
    --strip) STRIP=$2; shift ;;
    --no-wine) USE_WINE=0 ;;
    --wine) WINE=$2; shift ;;
    --bottle) BOTTLE=$2; shift ;;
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

# The objdump that reads the import tables: the build's, else the one beside the strip
OBJDUMP=$(sed -n 's/^CMAKE_OBJDUMP:FILEPATH=//p' "$BUILD/CMakeCache.txt" | head -1)
if [[ -z $OBJDUMP || ! -x $OBJDUMP ]]; then OBJDUMP=${STRIP%strip}objdump; fi
command -v "$OBJDUMP" > /dev/null || { echo "no objdump found ($OBJDUMP): the import check needs the mingw-w64 one" >&2; exit 1; }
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

cp LICENSE "$STAGE/LICENSE"
cp THIRD_PARTY_NOTICES.md "$STAGE/THIRD_PARTY_NOTICES.md"

# The README: four lines, the commit stamped in the first; CRLF so that Notepad shows the lines
{
  printf 'ZOMBI %s\n' "$COMMIT"
  printf 'To play: put the "Data" folder from your legally obtained copy of the game into the same folder as this file and the exe, then run the exe.\n'
  printf '\n'
  printf 'If you get a SmartScreen warning, ignore it; this isn'"'"'t malicious.\n'
  printf '\n'
  printf 'Logs are written to %%APPDATA%%\\zdecomp\\logs.\n'
  if [[ -d $STAGE/resources/vr ]]; then
    printf '\n'
    printf 'VR: connect the headset first (SteamVR or Quest Link running), then run PLAY-VR.bat instead of the exe.\n'
  fi
} | sed 's/$/\r/' > "$STAGE/README-WINDOWS.txt"

# A build with the headset view (docs/after-finishing/vr.md): its starter
if [[ -d $STAGE/resources/vr ]]; then
  printf '@echo off\r\ncd /d "%%~dp0"\r\nset ZD_VR=1\r\nstart "" ZOMBI.exe %%*\r\n' > "$STAGE/PLAY-VR.bat"
fi

# Nothing of the game goes into the zip: no Data folder, no archive
if find "$STAGE" \( -iname Data -o -iname '*.bfz' -o -iname '*.big' -o -iname '*.bik' \) | grep -q .; then
  echo "the package holds game data: stopped" >&2
  exit 1
fi

# --- The imports check ------------------------------------------------------------------------------------------------
# The DLLs Windows itself provides (system folder) and the Universal C Runtime's API sets (part of Windows 10 and 11), by the
# lower-case name an import table spells. What ZOMBI.exe, rabbids.dll and FFmpeg's DLLs import was listed from the build
# (objdump -p) and every name is one of these (ZOMBI.exe: kernel32, user32, gdi32, advapi32, shell32, ole32, oleaut32, winmm,
# imm32, setupapi, version; avutil: bcrypt); a new one has to be looked at before it is added: if it is not part of a
# plain Windows 10 install, it must go in the zip instead (with its licence in THIRD_PARTY_NOTICES.md).
is_windows_dll() {
  case $1 in
    kernel32.dll | user32.dll | gdi32.dll | advapi32.dll | shell32.dll | ole32.dll | oleaut32.dll) return 0 ;;
    winmm.dll | imm32.dll | setupapi.dll | version.dll | bcrypt.dll | ws2_32.dll) return 0 ;;
    api-ms-win-crt-*.dll) return 0 ;;
  esac
  return 1
}

# Every DLL a PE file imports, one name per line (objdump -p's "DLL Name:" lines)
pe_imports() {
  "$OBJDUMP" -p "$1" | sed -n 's/^[[:space:]]*DLL Name: //p'
}

# Fails (one line per problem) unless every PE file under $1 imports only allow-listed Windows DLLs or DLLs in $1
check_imports() {
  local folder=$1 pe dll low imports bad=0 count=0 present
  present=$(find "$folder" -type f | sed 's|.*/||' | tr 'A-Z' 'a-z')
  while IFS= read -r pe; do
    count=$((count + 1))
    imports=$(pe_imports "$pe") || { echo "import check: objdump cannot read ${pe#$folder/}" >&2; bad=1; continue; }
    while IFS= read -r dll; do
      [[ -n $dll ]] || continue
      low=$(printf '%s' "$dll" | tr 'A-Z' 'a-z')
      if is_windows_dll "$low"; then continue; fi
      if printf '%s\n' "$present" | grep -qxF "$low"; then continue; fi
      echo "import check: ${pe#$folder/} imports $dll, which is neither a Windows DLL on the allow-list nor in the package" >&2
      bad=1
    done <<< "$imports"
  done < <(find "$folder" -type f \( -iname '*.exe' -o -iname '*.dll' \) | sort)
  [[ $count -gt 0 ]] || { echo "import check: no .exe or .dll in $folder" >&2; return 1; }
  [[ $bad -eq 0 ]] || return 1
  echo "import check: $count PE files, every import is a Windows DLL or in the package"
}

check_imports "$STAGE" || { echo "the package would not start on a PC without the missing DLLs: stopped" >&2; exit 1; }

(cd "$OUT" && zip -q -r -9 -X "$NAME.zip" "$NAME")
echo "$OUT/$NAME.zip: $(du -h "$OUT/$NAME.zip" | cut -f1), build $COMMIT"
unzip -l "$OUT/$NAME.zip" | tail -n +4


# --- The Wine smoke ---------------------------------------------------------------------------------------------------------
# What this proves: the files in the zip are enough for the program to be loaded and to run its command line (a missing DLL
# is a loader failure, which Wine reports as exit 53 with nothing printed and Windows as a box "<name>.dll was not found").
# What it cannot: that the game runs (no Data, and the Vulkan backend is not in yet), or anything about a real Windows (Wine's
# loader is not Windows'). The program is the GUI-subsystem one, so the first run also proves that it prints on the terminal it
# was started from (Host/Platform/Windows/Console.cpp).
#
# The runs are headless: Wine's display driver is switched off (WINEDLLOVERRIDES=winemac.drv=), so no window opens on the Mac and
# no sound plays. A start-up that reaches one of the program's boxes or its folder picker therefore waits for a person who is
# not there: those runs are killed by their process id once the line they were waiting for is out, or at the limit. Whatever
# wine process the runs started (the server, its devices, the program) is stopped by its id at the end; processes that were
# there before are never touched. Nothing writes the person's saves or settings: ZD_SAVE_DIR and ZD_CONFIG_DIR are in the smoke
# folder (as Windows paths: Z: is Wine's view of the Mac's root).

# The wine-related processes of the moment (CrossOver's server, devices and wrapper, and the program), one pid per line
wine_processes() {
  ps -axo pid=,command= | grep -E 'wineserver|winedevice|winewrapper|wine-preloader|[.]\\ZOMBI[.]exe|C:\\windows\\' | grep -v grep | awk '{print $1}' | sort || true
}

# kill_tree PID: the process and every descendant, children first
kill_tree() {
  local child
  for child in $(pgrep -P "$1" 2> /dev/null || true); do kill_tree "$child"; done
  kill "$1" 2> /dev/null || true
}

# run_wine SECONDS OUT ERR UNTIL ARGS...: wine with the arguments, in the current folder, killed when the limit passes or, if UNTIL
# is not empty, as soon as that text (a regular expression) is in OUT or ERR. WINE_STATUS is its exit status, or 124 when it was
# still running and was killed.
run_wine() {
  local seconds=$1 out=$2 err=$3 until=$4 pid ticks=0
  shift 4
  "$WINE" --bottle "$BOTTLE" "$@" > "$out" 2> "$err" < /dev/null &
  pid=$!
  while kill -0 "$pid" 2> /dev/null; do
    if [[ $ticks -ge $((seconds * 10)) ]] || { [[ -n $until ]] && grep -qE "$until" "$out" "$err" 2> /dev/null; }; then
      kill_tree "$pid"
      wait "$pid" 2> /dev/null || true
      WINE_STATUS=124
      return 0
    fi
    sleep 0.1
    ticks=$((ticks + 1))
  done
  WINE_STATUS=0
  wait "$pid" || WINE_STATUS=$?
}

# Stops the wine processes that were not there at $1 (a list of pids): politely first, then for good
stop_new_wine_processes() {
  local before=$1 pid left tries
  for pid in $(wine_processes); do
    printf '%s\n' "$before" | grep -qx "$pid" || kill "$pid" 2> /dev/null || true
  done
  for tries in 1 2 3 4 5 6 7 8 9 10; do
    left=0
    for pid in $(wine_processes); do printf '%s\n' "$before" | grep -qx "$pid" || left=1; done
    [[ $left -eq 0 ]] && return 0
    sleep 0.5
  done
  for pid in $(wine_processes); do
    printf '%s\n' "$before" | grep -qx "$pid" || kill -9 "$pid" 2> /dev/null || true
  done
  sleep 1
}

wine_smoke() {
  if [[ $USE_WINE -eq 0 ]]; then echo "wine smoke: skipped (--no-wine)"; return 0; fi
  if [[ ! -x $WINE ]]; then echo "wine smoke: skipped, no wine at $WINE (--wine PROGRAM names another)"; return 0; fi

  local before smoke out err failed=0 winpath
  before=$(wine_processes)
  smoke=$(mktemp -d "${TMPDIR:-/tmp}/zd-wine-smoke.XXXXXX")
  unzip -q "$(cd "$OUT" && pwd)/$NAME.zip" -d "$smoke"
  mkdir -p "$smoke/save" "$smoke/config"
  out=$smoke/out.txt
  err=$smoke/err.txt
  winpath="Z:${smoke//\//\\}"
  export ZD_SAVE_DIR="$winpath\\save" ZD_CONFIG_DIR="$winpath\\config" WINEDLLOVERRIDES="winemac.drv="
  pushd "$smoke/$NAME" > /dev/null

  # 1. --list-switches: loads (every DLL found), reads the command line, prints the table on standard output, exits 0
  run_wine 60 "$out" "$err" '' ./ZOMBI.exe --list-switches
  if [[ $WINE_STATUS -eq 0 ]] && grep -q 'ZD_SAVE_DIR' "$out" && grep -q 'ZD_LOG_FILE' "$out"; then
    echo "wine smoke 1: ZOMBI.exe --list-switches exit 0, $(wc -l < "$out" | tr -d ' ') lines of switches on stdout"
  else
    echo "wine smoke 1 FAILED: ZOMBI.exe --list-switches exit $WINE_STATUS$([[ $WINE_STATUS -eq 53 ]] && echo ' (53: a DLL the program imports is missing)'), $(wc -l < "$out" | tr -d ' ') lines on stdout" >&2
    head -5 "$err" >&2
    failed=1
  fi

  # 2. no Data and no --data: past loading. With no folder given the program asks for one (a picker no one answers here), so it is
  # still running at the limit and is killed; a loader failure would have been exit 53 at once.
  run_wine 15 "$out" "$err" '' ./ZOMBI.exe
  if [[ $WINE_STATUS -eq 53 ]] || grep -qiE 'not found|c0000135|c000007b' "$out" "$err"; then
    echo "wine smoke 2 FAILED: ZOMBI.exe with no Data died while loading (exit $WINE_STATUS)" >&2
    head -5 "$err" >&2
    failed=1
  else
    echo "wine smoke 2: ZOMBI.exe with no Data got past loading (exit $WINE_STATUS$([[ $WINE_STATUS -eq 124 ]] && echo ': waiting at the folder picker, killed at the limit'))"
  fi

  # 3. a Data folder that is not there: the program's own start-up error, on standard error, proves its start-up ran to the end
  run_wine 30 "$out" "$err" 'Could not open BigFile' ./ZOMBI.exe --data "$winpath\\no-such-data"
  if grep -q 'Could not open BigFile' "$out" "$err"; then
    echo "wine smoke 3: ZOMBI.exe --data <no such folder> reported \"Could not open BigFile\" on the terminal (then waited at its box, killed)"
  else
    echo "wine smoke 3 FAILED: ZOMBI.exe --data <no such folder> exit $WINE_STATUS and no \"Could not open BigFile\" line" >&2
    head -5 "$err" >&2
    failed=1
  fi

  popd > /dev/null
  unset ZD_SAVE_DIR ZD_CONFIG_DIR WINEDLLOVERRIDES
  stop_new_wine_processes "$before"
  rm -rf "$smoke"
  [[ $failed -eq 0 ]] || return 1
}

wine_smoke || { rm -f "$OUT/$NAME.zip"; echo "the package does not run under Wine: stopped, and the zip removed" >&2; exit 1; }
