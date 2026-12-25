#!/bin/bash
# Runs a packaged build on a virtual 720x720 screen with software OpenGL ES: takes pictures of
# the menus, starts an NES game in the built-in player and records memory use.
# smoke-test.sh <games247 folder> <results folder>
set -uo pipefail

app=$1
results=$2
tools=$(cd "$(dirname "$0")" && pwd)
home=$(mktemp -d)
mkdir -p "$results" "$home/.games247/settings" "$home/.games247/cores" "$home/ROMs/nes"
python3 "$tools/make-test-rom.py" "$home/ROMs/nes/Green.nes"
cat > "$home/.games247/settings/es_settings.xml" <<S
<?xml version="1.0"?>
<string name="ROMDirectory" value="$home/ROMs" />
<bool name="BackgroundMusic" value="false" />
S
curl -fsS -o "$home/core.zip" \
    https://buildbot.libretro.com/nightly/linux/aarch64/latest/fceumm_libretro.so.zip
unzip -q "$home/core.zip" -d "$home/.games247/cores"

export DISPLAY=:77 SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEO_X11_FORCE_EGL=1
Xvfb :77 -screen 0 720x720x24 >/dev/null 2>&1 &
xvfb=$!
sleep 2
# The start script always uses its own home folder, so give it this one's contents.
rm -rf "$app/home"
mv "$home" "$app/home"
home=$app/home
sed -i "s#value=\"[^\"]*/ROMs\"#value=\"$home/ROMs\"#" "$home/.games247/settings/es_settings.xml"
"$app/../games247.sh" --resolution 720 720 &
starter=$!
for _ in $(seq 1 20); do pid=$(pgrep -x games247) && break; sleep 0.5; done
: "${pid:=0}"

failed=0
look() {
    if ! kill -0 $pid 2>/dev/null; then
        echo "FAILED: games247 isn't running any more ($1)"
        failed=1
        return
    fi
    import -window root "$results/$1.png"
    echo "$1: $(awk '/VmRSS|VmHWM/ {printf "%s %d MB  ", $1, $2 / 1024}' /proc/$pid/status)" |
        tee -a "$results/memory.txt"
}
key() { xdotool key --delay 120 "$1"; sleep "$2"; }

sleep 15; look 1-systems
key Return 3; look 2-games
key Return 12; look 3-playing
green=$(convert "$results/3-playing.png" -gravity center -crop 40x40+0+0 +repage -resize 1x1 -format '%[fx:g>r*1.3&&g>b*1.3]' info:)
[ "$green" = 1 ] || { echo "FAILED: the NES picture isn't on the screen"; failed=1; }

cp "$home/.games247/logs/es_log.txt" "$results/" 2>/dev/null
grep -E "GL (vendor|renderer|version)|LibretroCore|Error" "$results/es_log.txt" | head -30
kill $pid 2>/dev/null; wait $starter 2>/dev/null
cp "$app/games247-output.txt" "$results/output.txt"
head -12 "$results/output.txt" | cut -c1-600; tail -1 "$results/output.txt"
kill $xvfb
exit $failed
