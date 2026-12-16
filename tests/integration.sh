#!/bin/bash
# Keep simulated keyboard input, clipboard, and saved images in a private session.
set -euo pipefail
export NO_AT_BRIDGE=1 XDG_SESSION_TYPE=x11 GSETTINGS_BACKEND=memory LANG=ru_RU.UTF-8
app=${PHOTOGRAPHER_BIN:-"$PWD/build/photographer"}

if [[ $# == 0 ]]; then
    for compositor in --composite --no-composite; do
        echo "Marco $compositor"
        temp=$(mktemp -d)
        trap 'rm -rf "$temp"' EXIT
        HOME="$temp" XDG_CONFIG_HOME="$temp/config" XDG_CACHE_HOME="$temp/cache" \
            xvfb-run -a -e "$temp/xvfb.log" -s '-screen 0 1024x700x24' \
            dbus-run-session -- "$0" --inside "$compositor"
        rm -rf "$temp"
    done
    exit 0
fi
[[ "$1" == --inside ]]
document="$PWD/build/document"
cd "$HOME"
marco "$2" >wm.log 2>&1 &
wm=$!
sleep .6
kill -0 "$wm" || { cat wm.log; exit 1; }
xsetroot -solid '#85a5b4'
xmessage -bg '#ccee99' -geometry 410x220+225+170 -name Welcome 'Welcome!' 2>first.log &
sleep .25
xmessage -bg '#00cccc' -geometry 340x250+490+230 -name Two 'Two' 2>second.log &
sleep .25
"$app" --background >app.log 2>&1 &
pid=$!
trap 'cat app.log; kill "$pid" "$wm" 2>/dev/null || true' EXIT

wait_for() {
    for attempt in {1..60}; do
        if "$@" >/dev/null 2>&1; then return; fi
        sleep .05
    done
    echo "Timed out waiting for $*" >&2
    xwininfo -root -tree >&2
    return 1
}
overlay() { wait_for xdotool search --onlyvisible --name '^Photographer Capture$'; }
editor() {
    wait_for xdotool search --onlyvisible --name '^Фотограф$'
    sleep .18
}
read_png() {
    timeout 3 xclip -selection clipboard -target image/png -o >"$1.png"
    python3 - "$1.png" "$2" "$3" <<'PY'
from PIL import Image
import sys
im = Image.open(sys.argv[1]).convert("RGBA")
print(sys.argv[1], im.size)
assert im.size == (int(sys.argv[2]), int(sys.argv[3]))
PY
}

sleep .45
kill -0 "$pid"
old_focus=$(xdotool getwindowfocus)
xdotool key Super_L+Shift_L+s
overlay
xdotool mousemove 580 390 mousedown 1 mousemove 180 190 mouseup 1
wait_for xdotool search --onlyvisible --name "^Photographer Preview$"
[[ "$(xdotool getwindowfocus)" == "$old_focus" ]]
preview=$(xdotool search --onlyvisible --name "^Photographer Preview$")
xdotool mousemove --window "$preview" 132 40 click 1
editor
read_png rect 400 200

# A stroke changes a copy, undo restores the exact original, redo restores the stroke.
xdotool mousemove 448 350 mousedown 1 mousemove 580 370 mouseup 1 key ctrl+c
sleep .2
read_png marked 400 200
xdotool key ctrl+z ctrl+c
sleep .2
read_png undone 400 200
xdotool key ctrl+y ctrl+c
sleep .2
read_png redone 400 200
python3 - <<'PY'
from PIL import Image
def pixels(name):
    return Image.open(name + ".png").convert("RGBA").tobytes()
assert pixels("rect") != pixels("marked")
assert pixels("rect") == pixels("undone")
assert pixels("marked") == pixels("redone")
PY
xdotool key ctrl+s
wait_for xdotool search --onlyvisible --name 'Сохранить снимок'
sleep .35
xdotool key Return
wait_for bash -c 'compgen -G "Снимок*.png"'
sleep .15
python3 - <<'PY'
from glob import glob
from PIL import Image
saved = Image.open(glob("Снимок*.png")[0])
assert saved.convert("RGBA").tobytes() == Image.open("marked.png").convert("RGBA").tobytes()
PY

# Use the physical S key (Xvfb keycode 39) with a Cyrillic-only keymap and locks.
setxkbmap ru
xdotool key Caps_Lock Num_Lock
xdotool keydown Super_L keydown Shift_L key 39 keyup Shift_L keyup Super_L
overlay
xdotool key Escape
editor
read_png cancelled 400 200
cmp cancelled.png redone.png
xdotool key Caps_Lock Num_Lock
setxkbmap us
xdotool key Escape
sleep .15
# Closing the preview must not lose clipboard ownership.
read_png closed 400 200
cmp closed.png redone.png

"$app" --freehand
overlay
xdotool mousemove 150 220 mousedown 1 sleep .08 mousemove 450 220 sleep .08 \
        mousemove 150 420 sleep .08 mouseup 1
editor
read_png freehand 300 200
python3 - <<'PY'
from PIL import Image
im = Image.open("freehand.png").convert("RGBA")
assert im.getpixel((10, 10))[3] == 255 and im.getpixel((290, 190))[3] == 0
PY

"$app" --window
overlay
xdotool mousemove 350 280 click 1
editor
timeout 3 xclip -selection clipboard -target image/png -o >window.png
python3 - <<'PY'
from PIL import Image
im = Image.open("window.png").convert("RGB")
print("window.png", im.size)
assert 410 <= im.width <= 440 and 220 <= im.height < 270
assert im.getpixel((350, 150)) == (204, 238, 153), "part behind overlapping window missing"
PY

"$app" --rectangle
overlay
xdotool key 4
editor
read_png full 1024 700
"$app" --fullscreen
sleep .5
editor
read_png full_cli 1024 700
xdotool key Escape
sleep .25

# Fast consecutive captures must not include our own preview in the second PNG.
for pass in 1 2; do
    xdotool key Super_L+Shift_L+s
    overlay
    xdotool mousemove 669 56 click 1
    wait_for xdotool search --onlyvisible --name '^Photographer Preview$'
    read_png "quick$pass" 1024 700
done
cmp quick1.png quick2.png
"$app" --quit
wait "$pid"
# Restore the capture choice even across a daemon restart. Full screen must
# leave the toolbar usable until the user confirms the capture.
mode_file="$XDG_CONFIG_HOME/photographer/mode"
[[ $(cat "$mode_file") == fullscreen ]]
"$app" >>app.log 2>&1 &
pid=$!
overlay
xdotool key Return
editor
read_png restored 1024 700
xdotool key ctrl+n
overlay
xdotool key 2 Escape
editor
[[ $(cat "$mode_file") == freehand ]]
"$app" --quit
wait "$pid"
"$app" --background >>app.log 2>&1 &
pid=$!
sleep .4
xdotool key Super_L+Shift_L+s
overlay
xdotool mousemove 150 220 mousedown 1 sleep .08 mousemove 450 220 sleep .08 \
        mousemove 150 420 sleep .08 mouseup 1
wait_for xdotool search --onlyvisible --name '^Photographer Preview$'
read_png restored_contour 300 200
python3 - <<'PY'
from PIL import Image
assert Image.open("restored_contour.png").convert("RGBA").getpixel((290, 190))[3] == 0
PY

"$document" >document.log 2>&1 &
target=$!
wait_for xdotool search --onlyvisible --name '^Test Document$'
sleep .35
"$app" --rectangle
overlay
xdotool mousemove 140 180 mousedown 1 mousemove 780 440 mouseup 1
kill "$target"
wait "$target" 2>/dev/null || true
editor
[[ $(cat "$mode_file") == rectangle ]]
read_png document 640 260
id=$(xdotool search --onlyvisible --name '^Фотограф$' | head -1)
move() { xdotool mousemove --window "$id" "$1" "$2"; }
move 279 30
xdotool click 1
move 450 210
xdotool mousedown 1
move 500 210
xdotool mouseup 1 key ctrl+c
sleep .15
read_png circle 640 260
python3 - <<'PY'
from PIL import Image, ImageChops
before, after = [Image.open(path + ".png").convert("RGB") for path in ("document", "circle")]
bounds = ImageChops.difference(before, after).getbbox()
assert bounds
x, y, r, b = bounds
assert 102 <= r-x <= 106 and abs((b-y)-(r-x)) <= 1, bounds
center = ((x+r)//2, (y+b)//2)
assert before.getpixel(center) == after.getpixel(center)
PY
xdotool key ctrl+z ctrl+c
sleep .12
read_png no_circle 640 260
cmp document.png no_circle.png
xdotool key ctrl+y ctrl+c
sleep .12
read_png circle_redone 640 260
cmp circle.png circle_redone.png

text() { timeout 2 xclip -selection clipboard -target UTF8_STRING -o; }
copy_ready() {
    xdotool key ctrl+a ctrl+c
    text | grep -q 'Forest Lake'
}
move 514 28
xdotool click 1
wait_for copy_ready
text | grep 'Лесное озеро'
move 315 149
xdotool mousedown 1
move 456 150
xdotool mouseup 1 click 3
sleep .15
xdotool key Down Return
sleep .15
[[ $(text) == "Лесное озеро" ]]
move 310 184
xdotool click 1 key ctrl+c
sleep .12
[[ $(text) == Forest ]]
# A substring can be copied from the text pane, including Cyrillic characters.
move 80 310
xdotool click 1 key ctrl+Home keydown Shift_L key Right Right Right keyup Shift_L key ctrl+c
sleep .12
[[ $(text) == Мар ]]
echo "OCR selection, context menu and Unicode clipboard OK"

# Saving during OCR must include the circle but not the selection overlay.
xdotool key ctrl+s
wait_for xdotool search --onlyvisible --name 'Сохранить снимок'
sleep .35
xdotool key Return
wait_for bash -c '[[ $(compgen -G "Снимок*.png" | wc -l) == 2 ]]'
sleep .15
python3 - <<'PY'
from glob import glob
from PIL import Image
assert Image.open(sorted(glob("Снимок*.png"))[-1]).convert("RGBA").tobytes() == \
       Image.open("circle.png").convert("RGBA").tobytes()
PY
xdotool key Escape ctrl+c
sleep .15
read_png after_ocr 640 260
cmp circle.png after_ocr.png

# Start OCR via the context menu on an unmarked screenshot and cancel mid-job.
"$document" >>document.log 2>&1 &
target=$!
wait_for xdotool search --onlyvisible --name '^Test Document$'
sleep .35
"$app" --rectangle
overlay
xdotool mousemove 140 180 mousedown 1 mousemove 780 440 mouseup 1
kill "$target"
wait "$target" 2>/dev/null || true
editor
id=$(xdotool search --onlyvisible --name '^Фотограф$' | head -1)
move 430 184
xdotool click 3 key Down Return
wait_for copy_ready
xdotool key Escape Escape
sleep .2
"$app" --fullscreen
editor
xdotool key ctrl+t Escape ctrl+t Escape Escape
sleep .35
kill -0 "$pid"
# With no words, Ctrl+C must leave the image on the clipboard.
"$app" --rectangle
overlay
xdotool mousemove 70 550 mousedown 1 mousemove 200 620 mouseup 1
editor
read_png blank 130 70
xdotool key ctrl+t
sleep .75
xdotool key ctrl+c
read_png still_blank 130 70
cmp blank.png still_blank.png
"$app" --quit
wait "$pid"

if grep -E 'CRITICAL|WARNING|ERROR' app.log; then exit 1; fi
echo "OK"
