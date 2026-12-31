#!/usr/bin/env bash
# Run on a private Xvfb display. Record only the installed SDL window.
set -euo pipefail
app=${1:-build/chartplotter-front-end}
out=${2:-build/captures}
mkdir -p "$out"
XDG_DATA_HOME=$(mktemp -d)
export XDG_DATA_HOME
cleanup() {
    if [[ -n ${pid:-} ]]; then kill "$pid" 2>/dev/null || true; fi
    if [[ -n ${recorder:-} ]]; then kill "$recorder" 2>/dev/null || true; fi
    # Only the demo's isolated mode preference was written here.
    rm -f "$XDG_DATA_HOME/BBN/Chartplotter/mode"
    rmdir "$XDG_DATA_HOME/BBN/Chartplotter" "$XDG_DATA_HOME/BBN" "$XDG_DATA_HOME" 2>/dev/null || true
}
trap cleanup EXIT
"$app" --skip-setup >"$out/frontend.log" 2>&1 &
pid=$!
window=$(timeout 15s xdotool search --sync --onlyvisible --all --pid "$pid" --name '^BBN Chartplotter Front End$')
xdotool windowmove --sync "$window" 0 0 windowfocus --sync "$window" mousemove 2 470
grab=(-nostdin -loglevel error -y -f x11grab -window_id "$window" -draw_mouse 0)
key() { xdotool key --delay 60 "$@"; }
click() { xdotool mousemove --window "$window" "$1" "$2" click 1 mousemove 2 470; }
capture() {
    sleep .45
    ffmpeg "${grab[@]}" -framerate 30 -i "$DISPLAY" -frames:v 1 -threads 1 "$out/$1.png"
    test -s "$out/$1.png"
    test "$(ffprobe -v error -select_streams v -show_entries stream=width,height -of csv=s=x:p=0 "$out/$1.png")" = "${2:-800x480}"
}
changed() {
    if cmp -s "$out/$1.png" "$out/$2.png"; then
        echo "Window unchanged between $1 and $2" >&2
        exit 1
    fi
}

capture home
click 400 365
capture display-mode
changed home display-mode
key Escape 1
capture chart-day
key d Tab Tab Return 2
capture gauges-dusk
key d Tab Tab Tab Return 3
capture data-night
changed chart-day gauges-dusk
changed gauges-dusk data-night

key Home d Tab Return
sleep .5
ffmpeg "${grab[@]}" -framerate 12 -i "$DISPLAY" -t 9 -c:v libx264 -crf 15 \
    -pix_fmt yuv420p -movflags +faststart "$out/modes.mp4" &
recorder=$!
sleep 1
click 211 185
sleep 1
key equal
sleep .7
key r 2
sleep .9
key d
sleep .9
click 495 145
sleep 1
key 3
sleep .9
key d
sleep .8
click 495 205
wait "$recorder"
recorder=
test -s "$out/modes.mp4"
# Fail if a stalled event loop left a static recording.
frames=$(ffmpeg -v error -i "$out/modes.mp4" -vf 'fps=1,mpdecimate' -f framemd5 - | grep -c '^0,')
test "$frames" -ge 4

xdotool windowsize --sync "$window" 360 640
capture portrait-data 360x640
click 327 375
capture portrait-zoom 360x640
changed portrait-data portrait-zoom
key r 2
capture portrait-gauges 360x640
key Home
capture portrait-home 360x640
xdotool windowsize --sync "$window" 1200 720
key d Tab Return 2
capture large-gauges 1200x720
key Escape Escape
wait "$pid"
pid=
