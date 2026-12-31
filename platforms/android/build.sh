#!/usr/bin/env bash
# Builds CATui for Android without Gradle, to dist/CATui-android.apk.
#   platforms/android/build.sh [abi...]        armeabi-v7a (most projectors and TV boxes) and arm64-v8a by default
#   platforms/android/build.sh install [abi]   builds, installs and starts it with adb. Set ANDROID_SERIAL if there are several devices
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
. "$root/platforms/android/env.sh"
install=no
[ "${1:-}" = install ] && install=yes && shift
adb="$sdk/platform-tools/adb"
[ $# = 0 ] && [ $install = yes ] && set -- "$("$adb" shell getprop ro.product.cpu.abi | tr -d '\r')"
[ $# = 0 ] && set -- armeabi-v7a arm64-v8a

out="$root/build-android" apk="$out/apk" package="$root/dist/CATui-android.apk"
version="$(sed -n 's/^project(CATui VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")"
rm -rf "$apk" && mkdir -p "$apk/assets" "$apk/classes" "$apk/res/drawable" "$apk/dex"
for abi in "$@"; do
    . "$root/platforms/android/env.sh"  # sets the variables for this ABI
    "$root/platforms/android/deps.sh" "$abi"
    cmake -S "$root" -B "$out/$abi/app" -G Ninja "${toolchain[@]}" -DCMAKE_BUILD_TYPE=Release -DCATUI_SYMBOLS=ON -DCMAKE_FIND_ROOT_PATH="$out/$abi/deps" -DCMAKE_PREFIX_PATH="$out/$abi/deps" >"$out/$abi/app.log" || { tail -30 "$out/$abi/app.log"; exit 1; }
    cmake --build "$out/$abi/app" --target catui catui_program catui_media catui_party >"$out/$abi/app.log" 2>&1 || { grep -E "error|FAILED|undefined" -A6 "$out/$abi/app.log" | head -60; exit 1; }
    grep -E "warning:" -A3 "$out/$abi/app.log" || true
    lib="$apk/lib/$abi"
    mkdir -p "$lib"
    cp "$out/$abi/app/"lib{main,catui,catui_media,catui_party}.so "$out/$abi/deps/lib/libSDL3.so" "$ndk/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/$([ "$abi" = arm64-v8a ] && echo aarch64-linux-android || echo arm-linux-androideabi)/libc++_shared.so" "$lib"
    # Unstripped libraries are kept here for simpleperf and ndk-stack.
    "$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" "$lib"/*.so
done

# Assets are packed in a single file and extracted on the first start.
pack() { python3 -I "$root/platforms/android/pack.py" "$@"; }
pack "$apk/assets/assets.zip" "$root/assets"
# Licenses of the bundled software.
licenses="$apk/assets/licenses" && mkdir "$licenses"
cp "$root/LICENSE" "$licenses/CATui.txt" && cp "$root/third_party/README.md" "$licenses/README.md"
for text in "$root"/third_party/*/License.txt; do cp "$text" "$licenses/$(basename "$(dirname "$text")")-License.txt"; done
cp "$out"/sources/SDL3-*/LICENSE.txt "$licenses/SDL.txt" && cp "$out"/sources/curl-*/COPYING "$licenses/curl.txt" && cp "$out"/sources/mbedtls-*/LICENSE "$licenses/MbedTLS.txt"
cp -r "$root/platforms/android/res/." "$apk/res/"
cp "$root/assets/icon/catui-512.png" "$apk/res/drawable/icon.png"
"$tools/aapt2" compile --dir "$apk/res" -o "$apk/res.zip"
"$tools/aapt2" link -o "$apk/base.apk" -I "$platform" --manifest "$root/platforms/android/AndroidManifest.xml" -A "$apk/assets" -0 zip --version-code "$(date +%s)" --version-name "$version" \
    $([ "${CATUI_RELEASE:-}" ] || echo --debug-mode) "$apk/res.zip"

# SDL's activity and ours.
sdl_java="$(ls -d "$out"/sources/SDL3-*/android-project/app/src/main/java)"
find "$sdl_java" "$root/platforms/android/java" -name '*.java' >"$apk/java.txt"
"$JAVA_HOME/bin/javac" -nowarn -Xlint:none -source 11 -target 11 -classpath "$platform" -d "$apk/classes" @"$apk/java.txt" 2>&1 | grep -E "error" -A3 || true
"$tools/d8" --release --lib "$platform" --min-api "$api" --output "$apk/dex" $(find "$apk/classes" -name '*.class') >/dev/null
pack "$apk/base.apk" "$apk/dex"
pack "$apk/base.apk" "$apk/lib" lib

# Sign with the SDK's debug key. It has to be the same every time, or updates can't be installed.
key="$HOME/.android/debug.keystore"
mkdir -p "$HOME/.android"
[ -f "$key" ] || "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$key" -storepass android -keypass android -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US" 2>/dev/null
"$tools/zipalign" -f -p 4 "$apk/base.apk" "$apk/aligned.apk"
"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android --out "$apk/signed.apk" "$apk/aligned.apk"
mkdir -p "$root/dist"; mv "$apk/signed.apk" "$package"
echo "android: ok ($*)"
echo "  $package"
if [ $install = yes ]; then
    "$adb" install --no-incremental -r -g "$package"
    "$adb" shell am start -n xyz.catui.app/.CATui >/dev/null
fi
