#!/usr/bin/env bash
# Run inside a dedicated virtual display. Only the application window is recorded.
set -euo pipefail
app=${1:-build/bbn-chartplotter-front-end}
out=${2:-build/captures}
mkdir -p "$out"
"$app" >"$out/frontend.log" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
window=$(timeout 15s xdotool search --sync --onlyvisible --all --pid "$pid" --name '^BBN Chartplotter Front End$')
xdotool windowfocus --sync "$window"

ffmpeg -nostdin -loglevel error -y -f x11grab -window_id "$window" -draw_mouse 0 \
    -framerate 12 -i "$DISPLAY" -t 4 -c:v libx264 -crf 0 -pix_fmt yuv420p "$out/zoom.mp4" &
recorder=$!
sleep 1
xdotool key equal
sleep 1
xdotool key equal
sleep 1
xdotool key minus
wait "$recorder"
xdotool key Escape
wait "$pid"
trap - EXIT

for frame in 0 2; do
    ffmpeg -nostdin -loglevel error -y -ss "$frame.5" -i "$out/zoom.mp4" \
        -frames:v 1 "$out/frame-$frame.png"
    test -s "$out/frame-$frame.png"
done
if cmp -s "$out/frame-0.png" "$out/frame-2.png"; then
    echo "Zoom did not change the captured window" >&2
    exit 1
fi
