# Building CATui

- [Linux](#linux)
- [Windows](#windows)
- [Android](#android)
- [Party server](#party-server)

## Linux

### Requirements

- GCC or Clang with C++20 support
- CMake 3.20 or newer, Ninja and pkg-config
- libcurl 8.11 or newer
- X11 development headers
- SDL 3.4 (downloaded and built automatically if the system does not have it)

**Arch**

```bash
sudo pacman -S --needed base-devel cmake ninja sdl3 curl libx11 libxext libxcomposite libxdamage libxcb libxi libxcursor
```

**Debian 13, Ubuntu 25.04 or newer** (older releases ship an older version of curl)

```bash
sudo apt install build-essential cmake ninja-build pkg-config libcurl4-openssl-dev libx11-dev libx11-xcb-dev libxext-dev libxcomposite-dev \
    libxdamage-dev libxcb1-dev libxcb-dri3-dev libxcb-composite0-dev libxi-dev libxcursor-dev libxrandr-dev libxss-dev libxtst-dev libxkbcommon-dev \
    libwayland-dev wayland-protocols libdecor-0-dev libegl-dev libgl-dev libgles-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev
```

**Fedora**

```bash
sudo dnf install gcc-c++ cmake ninja-build pkgconf SDL3-devel libcurl-devel libX11-devel libXext-devel libXcomposite-devel libXdamage-devel \
    libxcb-devel libXi-devel libXcursor-devel
```

CATui also uses these at runtime:

- `python3`, to install items from the store
- XWayland, to show emulators and PC games on Wayland

### Build

```bash
platforms/linux/build.sh
```

This creates `dist/CATui-linux`. Run `catui` in it to start; no installation is needed.

To also add CATui to the app launcher:

```bash
platforms/linux/install.sh
```

The launcher entry points to `dist/CATui-linux`, so do not move or delete the source folder after installing. New versions are installed there from inside CATui, on x86-64.

### Package for other distributions

The normal build only runs on this system or a newer one. The one of the releases also runs on others:

```bash
platforms/linux/build.sh --portable
```

This also creates `dist/CATui-linux.zip`. SDL, curl and OpenSSL are built in, so it also needs the static library of OpenSSL (`libssl-dev` on Debian and Ubuntu) and `zip`, but not the packages of SDL and curl. X11 and OpenGL are those of the system.

The package needs the glibc of the system it was built on, or newer. Releases are built on Ubuntu 22.04 with GCC 12 (glibc 2.35), so they run on Ubuntu 22.04, Debian 12, Fedora 36, openSUSE Leap 15.6, or newer. [`release.yml`](../.github/workflows/release.yml) builds them and runs [`test.sh`](../platforms/linux/test.sh) on several distributions.

Builds use all cores. To use fewer, on any platform, set `CMAKE_BUILD_PARALLEL_LEVEL`:

```bash
CMAKE_BUILD_PARALLEL_LEVEL=4 platforms/linux/build.sh
```

## Windows

The Windows version is normally cross-compiled from Linux. It runs on 64-bit Windows 10 and 11.

### Requirements

```bash
sudo pacman -S --needed curl tar xz python              # Arch
sudo apt install curl tar xz-utils python3              # Debian, Ubuntu
sudo dnf install curl tar xz python3                    # Fedora
```

### Build

```bash
platforms/windows/build.sh
```

This creates:

- `dist/CATui-windows`, a portable folder. Run `catui.exe` to start; no installation is needed.
- `dist/CATui-windows.zip`, the same folder ready to share.

The Linux build in `build/` is not affected.

The first build downloads everything else it needs, so it takes longer and requires an internet connection. Nothing is installed on the system:

| Download | Source | Location |
|---|---|---|
| llvm-mingw (compiler) | GitHub releases, verified with SHA-256 | `~/.cache/catui-windows` |
| Python (included with CATui) | python.org, verified with SHA-256 | `~/.cache/catui-windows` |
| CMake and Ninja, if missing | GitHub releases, verified with SHA-256 | `~/.cache/catui-windows` |
| SDL and curl | Official releases, through CMake | `~/.cache/catui-windows/build` |

Set `CATUI_TOOLS=/other/folder` to use another location.

### Building on Windows

The same script works on Windows 10 and 11 in Git Bash, with CMake installed.

GitHub Actions also builds it, using [`release.yml`](../.github/workflows/release.yml). The workflow runs manually or when a version tag is pushed.

### Troubleshooting

| Problem | Solution |
|---|---|
| "is missing" | Install the package named in the message |
| "came wrong" | The download was incomplete or did not match its checksum, and was deleted. Run the script again |
| CMake fails | See the full log in `~/.cache/catui-windows/configure.log` |
| A build that used to work now fails | Run `rm -rf ~/.cache/catui-windows/build` and build again. The compiler is kept |
| Windows blocks the program | Local builds are [not signed](code-signing.md). In SmartScreen, choose More info, then Run anyway. Smart App Control may block it with no option to continue |

## Android

### Requirements

- Linux (x86_64)
- Android SDK with a platform, the build tools and the NDK
- JDK 17
- `git`, `curl`, `python3`, CMake and Ninja

Gradle is not used.

### Build

```bash
platforms/android/build.sh arm64-v8a      # most current devices
platforms/android/build.sh armeabi-v7a    # 32-bit devices, such as many projectors and TV boxes
platforms/android/build.sh install        # build, install and open on the device connected through adb
```

The package is saved as `dist/CATui-android.apk`. If the SDK is not in `~/Android/Sdk` or the JDK is not in the `PATH`, set `ANDROID_HOME` and `JAVA_HOME`.

Place your games in the `CATui/roms` folder on the device. The cores are in the store.

## Party server

The server for parties, accounts and friends is a Cloudflare Worker, kept in a separate private repository. CATui connects to the official server by default. To use another one, start CATui from the root of the repository with:

```bash
CATUI_PARTY_SERVER=ws://127.0.0.1:8787 dist/CATui-linux/catui
```
