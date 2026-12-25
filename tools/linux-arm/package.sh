#!/bin/bash
# Packages an ARM Linux build for handhelds: package.sh <output folder>, from the repository's
# folder after building.
set -euo pipefail

out=$1
app=$out/games247
rm -rf "$out"
mkdir -p "$app/lib"
cp games247 "$app/"
[ -f es-pdf-convert ] && cp es-pdf-convert "$app/"
strip "$app/games247"
cp -r resources themes "$app/"
# Keeps the folder itself out of the game list for ports.
touch "$app/noload.txt"
cp LICENSE "$app/" 2>/dev/null || true

# Left out completely: they have to come from the device. Everything else is only used when
# the device doesn't have it (see the start script).
skip='^(ld-linux.*|lib(c|m|dl|rt|pthread|resolv|gcc_s|stdc\+\+|GL|GLX|GLdispatch|OpenGL|EGL|GLESv2|gbm|SDL2.*|asound|vulkan))(-.*)?\.so.*'
for binary in "$app/games247" "$app/es-pdf-convert"; do
    [ -f "$binary" ] || continue
    ldd "$binary" | awk '$3 ~ /^\// {print $3}' | while read -r library; do
        name=$(basename "$library")
        [[ $name =~ $skip ]] || cp -nL "$library" "$app/lib/"
    done
done

cat > "$out/games247.sh" <<'S'
#!/bin/bash
# Starts games247. Copy this file and the games247 folder to the ports folder.
cd "$(dirname "$(readlink -f "$0")")/games247" || exit 1

# ROCKNIX: its controller settings, and which program its quit buttons stop.
if [ -f /etc/profile ]; then . /etc/profile; fi
if type set_kill >/dev/null 2>&1; then set_kill set "games247"; fi

# Files copied over the network aren't marked as programs.
chmod +x games247 es-pdf-convert 2>/dev/null

# Use the device's own libraries where it has them, as its graphics drivers need those, and
# the ones in the lib folder for the rest. The SD card may not support links, so /tmp it is.
libs=/tmp/games247-lib
rm -rf "$libs"
mkdir -p "$libs" home/.games247/settings
# The first time: use the games that are on the card already.
if [ ! -f home/.games247/settings/es_settings.xml ] && [ -d /storage/roms ]; then
    cat > home/.games247/settings/es_settings.xml <<X
<?xml version="1.0"?>
<string name="ROMDirectory" value="/storage/roms" />
<bool name="BackgroundMusic" value="false" />
X
fi
for library in "$PWD"/lib/*; do
    name=${library##*/}
    found=
    for folder in /usr/lib /lib /usr/lib/aarch64-linux-gnu; do
        if [ -e "$folder/$name" ]; then found=1; fi
    done
    if [ -z "$found" ]; then ln -s "$library" "$libs/$name"; fi
done
export LD_LIBRARY_PATH="$libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

{
    echo "games247 test build, $(date)"
    uname -a
    grep PRETTY_NAME /etc/os-release
    echo "WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-} DISPLAY=${DISPLAY:-}"
    echo "Libraries that are missing:"
    ldd ./games247 2>&1 | grep "not found"
    echo "Own libraries used: $(ls "$libs" | tr '\n' ' ')"
    free -m
} > games247-output.txt 2>&1
./games247 --home "$PWD/home" --debug "$@" >> games247-output.txt 2>&1
echo "games247 ended with code $?" >> games247-output.txt
S
chmod +x "$out/games247.sh" "$app/games247"
tar -C "$out" -czf "$out/games247-linux-arm.tar.gz" games247.sh games247
du -sh "$app" "$app"/* "$out/games247-linux-arm.tar.gz"
objdump -T "$app/games247" "$app"/lib/* | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1
