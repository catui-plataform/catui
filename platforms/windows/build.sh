#!/usr/bin/env bash
# Builds CATui for Windows, from Linux or from Git Bash on Windows:   platforms/windows/build.sh
# Downloads the compiler (llvm-mingw), Python and, if missing, CMake and Ninja to ~/.cache/catui-windows (CATUI_TOOLS), verifying their
# SHA-256. SDL and curl are built by CMake.
# Output: dist/CATui-windows and dist/CATui-windows.zip. CATUI_BUILD_SLOTS=n sets the number of cores (4).
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
tools="${CATUI_TOOLS:-$HOME/.cache/catui-windows}"
dir="${CATUI_BUILD:-$tools/build}"
out="${1:-$root/dist/CATui-windows}"
mkdir -p "$tools"
case "$(uname -s)-$(uname -m)" in
    Linux-x86_64) host=linux ;;
    MINGW*-x86_64 | MSYS*-x86_64) host=windows ;;
    *) echo "platforms/windows/build.sh: only from Linux or Windows of 64 bits (x86_64)" >&2; exit 1 ;;
esac
need() { command -v "$1" >/dev/null || { echo "platforms/windows/build.sh: $1 is missing: install it with the packages of your system" >&2; exit 1; }; }
need curl; need tar
[ $host = windows ] || need xz

# bring name url sha256: downloads and extracts to $tools/name, once
bring() {
    local to="$tools/$1" file="$tools/$1.part" tar=tar
    [ -d "$to" ] && return
    echo "bringing $1..."
    curl -fL --retry 3 --no-progress-meter -o "$file" "$2"
    echo "$3  $file" | sha256sum -c --quiet - || { rm -f "$file"; echo "platforms/windows/build.sh: $1 came wrong" >&2; exit 1; }
    rm -rf "$to.new"; mkdir "$to.new"
    case "$2" in
        *.zip)
            if [ $host = windows ]; then "$(cygpath "$SYSTEMROOT")/System32/tar.exe" -xf "$(cygpath -w "$file")" -C "$(cygpath -w "$to.new")"
            else python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$file" "$to.new"; fi ;;
        *) tar -xf "$file" -C "$to.new" ;;
    esac
    rm -f "$file"; mv "$to.new" "$to"
}

llvm=llvm-mingw-20261215 llvm_from=https://github.com/mstorsjo/llvm-mingw/releases/download/20261215
cmake=cmake-4.5.2 cmake_from=https://github.com/Kitware/CMake/releases/download/v4.5.2
ninja=ninja-1.13.2 ninja_from=https://github.com/ninja-build/ninja/releases/download/v1.13.2
python=python-3.13.14 python_from=https://www.python.org/ftp/python/3.13.14
[ $host = windows ] || need python3
jobs=()
if [ $host = linux ]; then
    bring $llvm $llvm_from/$llvm-ucrt-ubuntu-22.04-x86_64.tar.xz 7f4e94c4c3a22644d55d161c15c3c0cb4aae2373a83af87e460bb8c0af7058be & jobs+=($!)
    command -v ninja >/dev/null || { bring $ninja $ninja_from/ninja-linux.zip 5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6 & jobs+=($!); }
    command -v cmake >/dev/null || { bring $cmake $cmake_from/$cmake-linux-x86_64.tar.gz 0a00a79ae6bf9f829d9b88a9b1a770db7a5d6fc188cc18cdec698916ec9c257a & jobs+=($!); }
else
    need cmake
    bring $llvm $llvm_from/$llvm-ucrt-x86_64.zip 3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797 & jobs+=($!)
    command -v ninja >/dev/null || { bring $ninja $ninja_from/ninja-win.zip 07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65 & jobs+=($!); }
fi
bring $python $python_from/$python-embed-amd64.zip 90b4e5b9898b72d744650524bff92377c367f44bd5fbd09e3148656c080ad907 & jobs+=($!)
for job in "${jobs[@]}"; do wait "$job"; done
chmod +x "$tools/$ninja"/ninja* 2>/dev/null || true
export PATH="$PATH:$tools/$ninja:$tools/$cmake/$cmake-linux-x86_64/bin"
llvm_dir="$(echo "$tools/$llvm"/llvm-mingw-*)"
path() { if [ $host = windows ]; then cygpath -m "$1"; else echo "$1"; fi; }  # path format used by CMake
export CATUI_LLVM_MINGW="$(path "$llvm_dir")"

# Start over if the toolchain was moved.
grep -qsF "$(path "$root")/platforms/windows/toolchain.cmake" "$dir"/CMakeFiles/*/CMakeSystem.cmake || rm -rf "$dir/CMakeCache.txt" "$dir/CMakeFiles"
cmake -S "$(path "$root")" -B "$(path "$dir")" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$(path "$root")/platforms/windows/toolchain.cmake" ${CATUI_CMAKE:-} >"$tools/configure.log" 2>&1 ||
    { tail -40 "$tools/configure.log" >&2; exit 1; }
quiet=(); command -v nice >/dev/null && quiet=(nice -n 19)
"${quiet[@]}" ninja -C "$(path "$dir")" -j "${CATUI_BUILD_SLOTS:-4}" ${CATUI_TARGETS:-catui}

[ -d "$dir/python" ] || cp -r "$tools/$python" "$dir/python"  # lets the build folder run too, using the assets of the source tree

# Create the package in a temporary folder and rename it at the end.
rm -rf "$out.new"; mkdir -p "$out.new/python"
cp "$dir/catui.exe" "$dir/catui_media.exe" "$dir/catui_party.exe" "$root/LICENSE" "$out.new/"
cp -r "$root/assets" "$out.new/assets"
mkdir "$out.new/licenses"  # licenses of the bundled software
cp "$root/third_party/README.md" "$out.new/licenses/README.md"
for text in "$root"/third_party/*/License.txt; do cp "$text" "$out.new/licenses/$(basename "$(dirname "$text")")-License.txt"; done
cp "$dir/_deps/sdl3-src/LICENSE.txt" "$out.new/licenses/SDL.txt"; cp "$dir/_deps/curl-src/COPYING" "$out.new/licenses/curl.txt"
cp -r "$tools/$python/." "$out.new/python/"
# OneDrive or antivirus software may lock the folder for a moment, so retry.
rm -rf "$out"; for i in 1 2 3 4 5 6 7 8 9 10; do mv "$out.new" "$out" 2>/dev/null && break; [ $i -lt 10 ] || { echo "$out is in use"; exit 1; }; sleep 1; done
rm -f "$out.zip"
(cd "$(dirname "$out")" && if [ $host = windows ]; then "$(cygpath "$SYSTEMROOT")/System32/tar.exe" -a -cf "$(basename "$out").zip" "$(basename "$out")"
    else python3 -I -c 'import shutil, sys; shutil.make_archive(sys.argv[1], "zip", ".", sys.argv[1])' "$(basename "$out")"; fi)
echo "windows: ok"
echo "  $out/catui.exe"
echo "  $out.zip"
