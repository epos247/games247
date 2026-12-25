#!/bin/bash
# Packages an ARM Linux build for handhelds: package.sh <output folder>, from the repository's
# folder after building. Libraries that belong to the device (graphics, sound, SDL, the C and
# C++ runtimes) are left out, as they have to match its drivers.
set -euo pipefail

out=$1
app=$out/games247
rm -rf "$out"
mkdir -p "$app/lib"
cp games247 "$app/"
[ -f es-pdf-convert ] && cp es-pdf-convert "$app/"
strip "$app/games247"
cp -r resources themes "$app/"
cp LICENSE "$app/" 2>/dev/null || true

skip='^(ld-linux.*|lib(c|m|dl|rt|pthread|resolv|gcc_s|stdc\+\+|GL|GLX|GLdispatch|OpenGL|EGL|GLESv2|gbm|drm.*|SDL2.*|asound|pulse.*|X.*|xcb.*|wayland.*|xkbcommon.*|udev|systemd|dbus.*|vulkan|decor.*|nss_.*))(-.*)?\.so.*'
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
export LD_LIBRARY_PATH="$PWD/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p home
exec ./games247 --home "$PWD/home" "$@" > games247-output.txt 2>&1
S
chmod +x "$out/games247.sh" "$app/games247"
tar -C "$out" -czf "$out/games247-linux-arm.tar.gz" games247.sh games247
du -sh "$app" "$app"/* "$out/games247-linux-arm.tar.gz"
objdump -T "$app/games247" "$app"/lib/* | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1
