#!/usr/bin/env bash
# Builds CATui for Linux, to dist/CATui-linux. The compiler output stays in build.
#   platforms/linux/build.sh --portable   for other distributions too: SDL and curl are built in, and it also makes dist/CATui-linux.zip.
#                                         It needs the glibc of this system or newer, so releases are built on Ubuntu 22.04
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
dir="${CATUI_BUILD:-$root/build}" out="${CATUI_OUT:-$root/dist/CATui-linux}" portable=OFF
[ "${1:-}" = --portable ] && portable=ON dir="${CATUI_BUILD:-$root/build-linux-portable}"
cmake -S "$root" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCATUI_PORTABLE=$portable
cmake --build "$dir"

# Create the package in a temporary folder and rename it at the end.
rm -rf "$out.new"; mkdir -p "$out.new/licenses"
cp "$dir/catui" "$dir/catui_media" "$dir/catui_party" "$dir/libcatui_guard.so" "$root/LICENSE" "$out.new/"
cp -r "$root/assets" "$out.new/assets"
cp "$root/third_party/README.md" "$out.new/licenses/README.md"
for text in "$root"/third_party/*/License.txt; do cp "$text" "$out.new/licenses/$(basename "$(dirname "$text")")-License.txt"; done
if [ $portable = ON ]; then
    strip "$out.new"/catui* "$out.new/libcatui_guard.so"
    cp "$dir/_deps/sdl3-src/LICENSE.txt" "$out.new/licenses/SDL.txt"; cp "$dir/_deps/curl-src/COPYING" "$out.new/licenses/curl.txt"
    # Debian and Ubuntu keep the license of OpenSSL here.
    [ ! -f /usr/share/doc/libssl-dev/copyright ] || cp /usr/share/doc/libssl-dev/copyright "$out.new/licenses/OpenSSL.txt"
fi
rm -rf "$out"; mv "$out.new" "$out"
echo "linux: ok"
echo "  $out/catui"
[ $portable = ON ] || exit 0
rm -f "$out.zip"
(cd "$(dirname "$out")" && zip -qry "$(basename "$out").zip" "$(basename "$out")")
echo "  $out.zip"
