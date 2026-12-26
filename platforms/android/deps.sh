#!/usr/bin/env bash
# Builds the dependencies for Android once per ABI, to build-android/<abi>/deps: SDL (the official package can't start processes),
# curl with Mbed TLS, and the included cores.
#   platforms/android/deps.sh <abi>      called by platforms/android/build.sh
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
abi="$1" out="$root/build-android/$1" got="$root/build-android/downloads" src="$root/build-android/sources"
. "$root/platforms/android/env.sh"
mkdir -p "$out" "$got" "$src"

. "$root/platforms/versions.sh"
SDL=$SDL_VERSION CURL=$CURL_VERSION TLS=3.6.8
# Same commit as the core in the store. Netplay needs identical cores on all platforms, or the games may desync.
SNES9X=fae2fea08f74180759ef540ee94259213f503480

bring() {  # url sha256 folder: downloads and extracts a file, once
    local file="$got/${1##*/}"
    [ -f "$file" ] || curl -fsSL -o "$file" "$1"
    echo "$2  $file" | sha256sum -c --quiet
    [ -d "$src/$3" ] || tar -xf "$file" -C "$src"
}
bring "https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL3-$SDL.tar.gz" "$SDL_SHA256" "SDL3-$SDL"
bring "https://github.com/curl/curl/releases/download/curl-${CURL//./_}/curl-$CURL.tar.xz" "$CURL_SHA256" "curl-$CURL"
bring "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$TLS/mbedtls-$TLS.tar.bz2" bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b "mbedtls-$TLS"
[ -d "$src/snes9x" ] || git clone -q --filter=blob:none https://github.com/libretro/snes9x.git "$src/snes9x"
[ "$(git -C "$src/snes9x" rev-parse HEAD)" = "$SNES9X" ] || git -C "$src/snes9x" checkout -q "$SNES9X"

make_one() {  # name source options...: builds and installs a dependency, once per version and options
    local name="$1" from="$2" mark="$out/deps/$1.made"
    shift
    [ -f "$mark" ] && [ "$(cat "$mark")" = "$*" ] && return
    shift
    echo "$name ($abi)"
    cmake -S "$from" -B "$out/$name" -G Ninja "${toolchain[@]}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$out/deps" -DCMAKE_FIND_ROOT_PATH="$out/deps" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_C_COMPILER_LAUNCHER="$root/scripts/build-slot.sh" -DCMAKE_CXX_COMPILER_LAUNCHER="$root/scripts/build-slot.sh" "$@" >"$out/$name.log" 2>&1 &&
        nice -n 19 ninja -C "$out/$name" -j 4 install >>"$out/$name.log" 2>&1 || { tail -30 "$out/$name.log"; exit 1; }
    echo "$from $*" >"$mark"
}
make_core() {
    # ndk-build optimizes 32 bit builds for size. We need speed to run a frame in 16 ms.
    local fast="-O3"
    [ "$abi" = armeabi-v7a ] && fast="-O3 -marm -mcpu=cortex-a7 -mfpu=neon-vfpv4"
    [ "$(cat "$out/cores/snes9x.made" 2>/dev/null)" = "$SNES9X $fast" ] && return
    echo "snes9x ($abi)"
    local jni="$src/snes9x/libretro/jni"
    nice -n 19 "$ndk/ndk-build" -j2 -C "$jni/.." NDK_PROJECT_PATH="$jni/.." APP_BUILD_SCRIPT="$jni/Android.mk" NDK_APPLICATION_MK="$jni/Application.mk" APP_ABI="$abi" APP_PLATFORM="android-$api" APP_OPTIM=release APP_CFLAGS="$fast" \
        NDK_OUT="$out/snes9x/obj" NDK_LIBS_OUT="$out/snes9x/libs" >"$out/snes9x.log" 2>&1 || { tail -30 "$out/snes9x.log"; exit 1; }
    cp "$out/snes9x/libs/$abi/libretro.so" "$out/cores/snes9x_libretro.so"  # name expected by CATui
    echo "$SNES9X $fast" >"$out/cores/snes9x.made"
}
make_curl() {
    make_one mbedtls "$src/mbedtls-$TLS" -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
    # Use the certificates of the system.
    make_one curl "$src/curl-$CURL" -DBUILD_CURL_EXE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_TESTING=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
        -DCURL_USE_MBEDTLS=ON -DCURL_ENABLE_SSL=ON -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=/system/etc/security/cacerts -DHTTP_ONLY=ON -DCURL_DISABLE_WEBSOCKETS=OFF \
        -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_NGHTTP2=OFF -DUSE_LIBIDN2=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_ZLIB=OFF -DENABLE_THREADED_RESOLVER=ON
}
mkdir -p "$out/deps" "$out/cores"
make_curl & curl=$!  # these don't depend on each other
make_core & core=$!
# SDL disables process support on Android, but it works since Android 9 (posix_spawn).
sed -i 's/^elseif(NOT ANDROID)$/else()/' "$src/SDL3-$SDL/CMakeLists.txt"
grep -q 'SDL_PROCESS_POSIX 1' "$out/sdl/include-config-release/build_config/SDL_build_config.h" 2>/dev/null || rm -f "$out/deps/sdl.made"
make_one sdl "$src/SDL3-$SDL" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_RENDER=OFF -DSDL_GPU=OFF -DSDL_VULKAN=OFF -DSDL_CAMERA=OFF
wait $curl && wait $core
