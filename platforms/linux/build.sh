#!/usr/bin/env bash
# Builds CATui for Linux, to dist/CATui-linux. The compiler output stays in build.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
dir="$root/build" out="$root/dist/CATui-linux"
cmake -S "$root" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$dir"

# Create the package in a temporary folder and rename it at the end.
rm -rf "$out.new"; mkdir -p "$out.new/licenses"
cp "$dir/catui" "$dir/catui_media" "$dir/catui_party" "$dir/libcatui_guard.so" "$root/LICENSE" "$out.new/"
cp -r "$root/assets" "$out.new/assets"
cp "$root/third_party/README.md" "$out.new/licenses/README.md"
for text in "$root"/third_party/*/License.txt; do cp "$text" "$out.new/licenses/$(basename "$(dirname "$text")")-License.txt"; done
rm -rf "$out"; mv "$out.new" "$out"
echo "linux: ok"
echo "  $out/catui"
