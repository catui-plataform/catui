# Locates the Android SDK, NDK and JDK. Override with ANDROID_HOME and JAVA_HOME.
sdk="${ANDROID_HOME:-$HOME/Android/Sdk}"
if [ -z "${JAVA_HOME:-}" ]; then
    javac="$(command -v javac)" || { echo "missing: a JDK (install one or set JAVA_HOME)"; exit 1; }
    JAVA_HOME="$(dirname "$(dirname "$(readlink -f "$javac")")")"
fi
export JAVA_HOME
export PATH="$JAVA_HOME/bin:$PATH"  # needed by d8 and apksigner
newest() { ls -d "$1"/* 2>/dev/null | sort -V | tail -1; }
ndk="$(newest "$sdk/ndk")" tools="$(newest "$sdk/build-tools")" platform="$(newest "$sdk/platforms")/android.jar"
for need in "$ndk/ndk-build" "$tools/aapt2" "$platform" "$JAVA_HOME/bin/javac"; do
    [ -e "$need" ] || { echo "missing: $need (the SDK of Android with its NDK, and a JDK)"; exit 1; }
done
api=28  # Android 9, the first with posix_spawn
toolchain=(-DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" -DANDROID_ABI="${abi:-}" -DANDROID_PLATFORM="android-$api" -DANDROID_STL=c++_shared)
