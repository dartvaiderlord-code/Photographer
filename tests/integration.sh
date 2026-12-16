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
settings_file="$XDG_CONFIG_HOME/photographer/settings.ini"
settings() {
    wait_for xdotool search --onlyvisible --name '^Настройки Фотографа$'
    pref=$(xdotool search --onlyvisible --name '^Настройки Фотографа$' | head -1)
    sleep .18
}
ocr_popup() { xdotool search --onlyvisible --name '^Photographer OCR$'; }
no_ocr_popup() { ! ocr_popup >/dev/null; }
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
# The gear is to the left of the close button. Changing the theme does
# not take a screenshot or leave the active capture session.
"$app" --rectangle
overlay
xdotool mousemove 715 47 click 1
settings
xdotool mousemove --window "$pref" 350 70 click 1
wait_for grep -qx theme=dark "$settings_file"
grep -qx show-popup=true "$settings_file"
xdotool mousemove --window "$pref" 210 70 click 1
wait_for grep -qx theme=light "$settings_file"
xdotool mousemove --window "$pref" 82 70 click 1
wait_for grep -qx theme=system "$settings_file"
xdotool key Escape
overlay
xdotool mousemove 761 47 click 1
sleep .2
if xdotool search --onlyvisible --name '^Photographer (Capture|Preview)$|^Настройки Фотографа$|^Фотограф$'; then
    exit 1
fi
echo "Capture settings, three themes and close button OK"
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
sleep .55
no_ocr_popup
focus=$(xdotool getwindowfocus)
wait_for copy_ready
wait_for ocr_popup
[[ $(xdotool getwindowfocus) == "$focus" ]]
text | grep 'Лесное озеро'
move 230 188
xdotool mousedown 1
move 428 188
xdotool mouseup 1 click 3
sleep .15
xdotool key Down Return
sleep .15
[[ $(text) == "Лесное озеро" ]]
wait_for ocr_popup
move 235 239
xdotool click 1 key ctrl+c
sleep .12
[[ $(text) == Forest ]]
# Character selection still works without a text pane, including Cyrillic.
xdotool key ctrl+Home keydown Shift_L key Right Right Right keyup Shift_L key ctrl+c
sleep .12
[[ $(text) == Мар ]]
wait_for ocr_popup
[[ $(ocr_popup | wc -l) == 1 ]]
sleep 5.2
no_ocr_popup
[[ $(text) == Мар ]]
echo "OCR selection, context menu, Unicode clipboard and popup timeout OK"

# A disabled popup must not block copying or affect snapshot notifications.
xdotool key ctrl+c
wait_for ocr_popup
xdotool key ctrl+comma
settings
no_ocr_popup
xdotool mousemove --window "$pref" 390 132 click 1
wait_for grep -qx show-popup=false "$settings_file"
xdotool key Escape
sleep .2
xdotool key ctrl+a ctrl+c
sleep .15
text | grep 'Forest Lake'
no_ocr_popup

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

"$app" --quit
wait "$pid"
"$app" --settings >>app.log 2>&1 &
pid=$!
settings
xdotool key Escape
sleep .2
xdotool key Super_L+Shift_L+s
overlay
xdotool mousemove 160 240 mousedown 1 mousemove 310 370 mouseup 1
wait_for xdotool search --onlyvisible --name '^Photographer Preview$'
no_ocr_popup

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
sleep .2
no_ocr_popup
move 621 29
xdotool click 1
settings
xdotool mousemove --window "$pref" 390 132 click 1
wait_for grep -qx show-popup=true "$settings_file"
xdotool key Escape
sleep .2
move 720 28
xdotool click 1
wait_for ocr_popup
text | grep 'Forest Lake'
xdotool key Escape Escape
sleep .2
no_ocr_popup
echo "OCR popup preference across restart and toolbar copy OK"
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
no_ocr_popup
read_png still_blank 130 70
cmp blank.png still_blank.png
"$app" --quit
wait "$pid"

# Change hotkeys through the same key recorder used on the desktop.
open_keys() {
    settings
    xdotool mousemove --window "$pref" 207 190 click 1
    wait_for xdotool search --onlyvisible --name '^Горячие клавиши$'
    keys=$(xdotool search --onlyvisible --name '^Горячие клавиши$' | head -1)
    sleep .2
}
bind_key() {
    xdotool mousemove --window "$keys" 406 "$1" click 1 key "$2"
    sleep .12
}
close_keys() {
    xdotool key Escape
    sleep .15
    xdotool key Escape
    sleep .2
}
"$app" --settings >>app.log 2>&1 &
pid=$!
open_keys
bind_key 114 ctrl+alt+p
wait_for grep -q '^capture=' "$settings_file"
cp "$settings_file" pending.ini
# A combination taken by Marco, a duplicate, a printable key and Esc leave
# the configuration intact and the previous registration in place.
bind_key 114 alt+Tab
bind_key 382 alt+Tab
bind_key 152 ctrl+alt+p
bind_key 152 ctrl+c
bind_key 152 g
bind_key 114 Escape
cmp pending.ini "$settings_file"
bind_key 152 Super_L+Shift_L+s
bind_key 191 F8
bind_key 229 ctrl+shift+F8
bind_key 267 ctrl+shift+F10
bind_key 344 ctrl+shift+n
bind_key 382 ctrl+shift+c
bind_key 456 F7
for action in rectangle freehand window fullscreen new copy ocr; do
    grep -q "^$action=" "$settings_file"
done
xdotool mousemove --window "$keys" 135 360 click --repeat 12 --delay 35 5
sleep .25
bind_key 120 k
bind_key 313 F6
grep -q '^circle=' "$settings_file"
grep -q '^pick-freehand=' "$settings_file"
close_keys
xdotool key ctrl+alt+p
overlay
xdotool key F6
wait_for grep -qx freehand "$mode_file"
xdotool key 1
wait_for grep -qx rectangle "$mode_file"
xdotool key Escape
sleep .15
xdotool key F8
overlay
[[ $(cat "$mode_file") == freehand ]]
xdotool key Escape
sleep .12
xdotool key ctrl+shift+F8
overlay
[[ $(cat "$mode_file") == window ]]
xdotool key Escape
sleep .12
xdotool key ctrl+shift+F10
wait_for xdotool search --onlyvisible --name '^Photographer Preview$'
read_png shortcut_screen 1024 700
xdotool key Super_L+Shift_L+s
overlay
[[ $(cat "$mode_file") == rectangle ]]
xdotool key Escape
echo "Live global shortcuts, duplicate and X11 grab conflict OK"

# New editor bindings must replace the old ones, including in OCR.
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
xdotool key F7
sleep .7
xdotool key ctrl+a ctrl+c
read_png old_copy 640 260
copy_custom() {
    xdotool key ctrl+a ctrl+shift+c
    text | grep -q 'Forest Lake'
}
wait_for copy_custom
wait_for ocr_popup
xdotool key ctrl+shift+n
overlay
xdotool key Escape
editor
"$app" --quit
wait "$pid"
echo "Remapped editor, OCR and clipboard shortcuts OK"

# Launch with just the Russian layout. P is keycode 33 and comma is 59.
setxkbmap ru
"$app" --background >>app.log 2>&1 &
pid=$!
sleep .55
xdotool key Caps_Lock Num_Lock
xdotool keydown Control_L keydown Alt_L key 33 keyup Alt_L keyup Control_L
overlay
xdotool keydown Control_L key 59 keyup Control_L
settings
xdotool key Caps_Lock Num_Lock
setxkbmap us
open_keys
bind_key 191 BackSpace
if grep -q '^freehand=' "$settings_file"; then exit 1; fi
close_keys
overlay
xdotool key Escape
sleep .2
xdotool key F8
sleep .25
if xdotool search --onlyvisible --name '^Photographer Capture$'; then exit 1; fi
# The default global combination currently belongs to rectangle selection.
"$app" --settings
open_keys
xdotool mousemove --window "$keys" 302 508 click 1
sleep .2
if grep -q '^\[Shortcuts\]' "$settings_file"; then exit 1; fi
grep -qx 'theme=system' "$settings_file"
grep -qx 'show-popup=true' "$settings_file"
close_keys
xdotool key ctrl+alt+p
sleep .25
if xdotool search --onlyvisible --name '^Photographer Capture$'; then exit 1; fi
xdotool key Super_L+Shift_L+s
overlay
xdotool key Escape
"$app" --quit
wait "$pid"
echo "Shortcut persistence with Cyrillic, clearing and defaults OK"

if grep -E 'CRITICAL|WARNING|ERROR' app.log; then exit 1; fi
echo "OK"
