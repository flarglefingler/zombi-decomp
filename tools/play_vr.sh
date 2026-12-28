#!/bin/bash
# Play in a Quest over USB through OXRSys (docs/after-finishing/vr.md): the cable's ports, the game, then the headset's app.
# The game goes first: the app falls back to Wi-Fi when nothing answers on the cable.
#
#   tools/play_vr.sh [more of the game's options]
#
# ZD_BUILD, ZD_DATA: the ZD_VR build's folder and the game's Data. ZD_SAVE_DIR, ZD_CONFIG_DIR: VR has its own saves and
# settings. The log is vr.log beside the saves. Ctrl-C, or the game's own Quit, ends it.
set -u

cache="$HOME/.cache/zdecomp"
game="${ZD_BUILD:-$cache/vr}/ZOMBI.app/Contents/MacOS/ZOMBI"
data="${ZD_DATA:-$cache/data/Data}"
export ZD_SAVE_DIR="${ZD_SAVE_DIR:-$cache/vr-save}" ZD_CONFIG_DIR="${ZD_CONFIG_DIR:-$cache/vr-config}"
export ZD_VR=1 ZD_LOG_FILE="${ZD_LOG_FILE:-$cache/vr.log}"
app=net.demonixis.oxrsys.android
streamed="$cache/vr-stream.log"

fail() { echo "play_vr: $1" >&2; exit 1; }
[ -x "$game" ] || fail "no VR build at $game (cmake -DZD_VR=ON)"
[ -d "$data" ] || fail "no game data at $data"
command -v adb >/dev/null || fail "adb is not installed"
[ "$(adb get-state 2>/dev/null)" = device ] || fail "no headset on the cable: plug it in, put it on and allow USB debugging"
pgrep -f "$game" >/dev/null && fail "the game is running already"
mkdir -p "$ZD_SAVE_DIR" "$ZD_CONFIG_DIR"

for port in 9944 9945 9946 9948; do adb reverse "tcp:$port" "tcp:$port" >/dev/null || fail "adb reverse $port"; done
echo "play_vr: runtime ${XR_RUNTIME_JSON:-$(readlink "$HOME/.config/openxr/1/active_runtime.json")}"
adb shell am force-stop "$app"
: >"$streamed"
"$game" --data "$data" "$@" >"$streamed" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null' INT TERM

for _ in $(seq 60); do
    grep -q "listeners active" "$streamed" && break
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.5
done
if ! kill -0 "$pid" 2>/dev/null; then
    tail -5 "$streamed" >&2
    fail "the game ended at its start"
fi

adb shell monkey -p "$app" -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1
echo "play_vr: started, put the headset on"
wait "$pid"
