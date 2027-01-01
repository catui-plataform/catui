# Third-party components

CATui is licensed under the [GPL-3.0](../LICENSE). This page lists the code, assets and services it uses that come from other projects.

| Component | Used for | License |
|---|---|---|
| [curl](#libcurl) | Downloads, parties and accounts | curl (MIT/X style) |
| [dr_libs](#dr_libs) | MP3 decoding | Public domain or MIT-0 |
| [FidelityFX Super Resolution](#fidelityfx-super-resolution) | A screen filter | MIT |
| [Mbed TLS](#mbed-tls) | Secure connections on Android | Apache-2.0 or GPL-2.0-or-later |
| [OpenGL headers](#opengl-headers) | Rendering | MIT |
| [OpenSSL](#openssl) | Secure connections on Linux | Apache-2.0 |
| [iiDB](#iidb) | Game artwork and sounds | Online service, see below |
| [RetroAchievements](#retroachievements) | Achievements | Online service, see below |
| [LaunchBox Games Database](#launchbox-games-database) | Game logos and artwork | Online service, see below |
| [FFmpeg](#ffmpeg) | Animations of the home | Installed from the store, see below |
| [GE-Proton](#ge-proton) | Windows games on Linux | Downloaded when the player asks, see below |
| [Python](#python) | Included in the Windows package | PSF-2.0 |
| [Kenney Input Prompts](#kenney-input-prompts) | Button icons | CC0 |
| [Kenney Input Prompts Pixel 16x](#kenney-input-prompts-pixel-16x) | Default button icons | CC0 |
| [libretro API](#libretro-api) | Running emulator cores | MIT |
| [libchdr](#libchdr) | Disc images in the CHD format | BSD 3-Clause |
| [rcheevos](#rcheevos) | RetroAchievements | MIT |
| [SDL dynapi tables](#sdl-dynapi-tables) | Virtual controllers for emulators | zlib |
| [SDL](#sdl) | Windows, input and audio | zlib |
| [simplewebp](#simplewebp) | WebP decoding | BSD 3-Clause |
| [stb](#stb) | Images, fonts and Ogg Vorbis | Public domain or MIT |
| [Vulkan headers](#vulkan-headers-and-frame-generation) | Frame generation | Apache-2.0 |
| [Xelu's prompts](#xelus-controller-and-key-prompts) | Button icons | CC0 |

Credits for fonts, sounds, emulator icons and controller art are kept next to the files, in [`assets`](../assets).

## Code

### libcurl

By Daniel Stenberg and contributors: https://curl.se. Distributed under the [curl license](https://curl.se/docs/copyright.html).

There is no copy in this folder. It is built with CATui, except for local builds on Linux, which link it from the system. Only the helper programs `catui_media` (game media) and `catui_party` (parties, accounts and achievements) link to it.

### dr_libs

`dr_mp3.h` v0.7.5, by David Reid: https://github.com/mackron/dr_libs. Public domain or MIT No Attribution; the full text is at the end of the header.

The audio mixer uses it to play MP3 files, such as the game sounds from iiDB.

### FidelityFX Super Resolution

By Advanced Micro Devices: https://github.com/GPUOpen-Effects/FidelityFX-FSR. MIT; the notice is at the top of the file.

`assets/filters/fsr.glsl` is the upscaling of version 1.0 (EASU), rewritten for one pass.

### Mbed TLS

By the Mbed TLS contributors: https://github.com/Mbed-TLS/mbedtls. Apache-2.0 or GPL-2.0-or-later. Downloaded and built only for the Android package, where curl uses it.

### OpenGL headers

By The Khronos Group, in `gl/`. MIT; the notice is at the top of each file.

### OpenSSL

By the OpenSSL project: https://openssl-library.org. Apache-2.0. The Linux package of the releases includes the one of Ubuntu, where curl uses it.

### libretro API

`libretro.h`, by the RetroArch team: https://github.com/libretro/RetroArch. MIT; the notice is at the top of the file.

### SDL

By Sam Lantinga and the SDL contributors: https://libsdl.org. zlib license. There is no copy of the library in this folder: it is linked from the system or downloaded during the build.

### SDL dynapi tables

Unmodified SDL headers. zlib license; the notice is at the top of each file.

- [SDL2 2.32.10](https://github.com/libsdl-org/SDL/blob/release-2.32.10/src/dynapi/SDL_dynapi_procs.h)
- [SDL3 3.4.18](https://github.com/libsdl-org/SDL/blob/release-3.4.18/src/dynapi/SDL_dynapi_procs.h)

`src/session/guard/sdl_pads.hpp` expands them into the list of SDL functions, in the order an emulator requests them through `SDL_DYNAPI_entry`. This lets CATui replace a few of those functions with its virtual controllers.

### simplewebp

`simplewebp.h`, by Miku AuahDark, based on Google's libwebp: https://github.com/MikuAuahDark/simplewebp. BSD 3-Clause with Google's patent grant; see [License.txt](simplewebp/License.txt).

Only `catui_media` uses it, to convert WebP images from iiDB to PNG.

### libchdr

v0.3.0, by Romain Tisserand and contributors: https://github.com/rtissera/libchdr. BSD 3-Clause; see [License.txt](libchdr/License.txt).

It includes, in `deps` and `include/dr_libs`, the decoder of the [LZMA SDK](https://www.7-zip.org/sdk.html) by Igor Pavlov (public domain), [miniz](https://github.com/richgel999/miniz) by Rich Geldreich and contributors (MIT), the decoder of [Zstandard](https://github.com/facebook/zstd) by Meta (BSD 3-Clause) and `dr_flac` by David Reid (public domain or MIT-0).

Left out: its tests, build files and the assembly versions of LZMA.

### rcheevos

v12.5.0, by RetroAchievements.org: https://github.com/RetroAchievements/rcheevos. MIT; see [License.txt](rcheevos/License.txt).

Left out: RAIntegration, the validator and the hashing of encrypted 3DS games.

### stb

`stb_image.h`, `stb_image_write.h`, `stb_truetype.h` and `stb_vorbis.c`, by Sean Barrett and contributors: https://github.com/nothings/stb. Public domain or MIT.

`stb_truetype.h` is the slightly modified version distributed with [Dear ImGui](https://github.com/ocornut/imgui).

### Vulkan headers and frame generation

Vulkan headers, version 350, by The Khronos Group. Apache-2.0. Only the headers are included; the Vulkan library itself is the one installed on the system.

Frame generation (`src/gfx/frame_gen.cpp`) also builds on the following work:

- The LSFG 3.1 pipeline follows [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) (Copyright 2025 lsfg-vk, GPL-3.0-or-later), from before version 2, as adapted by [Eden](https://git.eden-emu.dev/eden-emu/eden) (Copyright 2026 Eden Emulator Project, GPL-3.0-or-later). lsfg-vk 2.0 uses CC BY-NC-ND 4.0, which is not compatible with the GPL, and none of its code is used.
- The LSFG 4 pipeline was written from the bindings, sizes and layers declared by the shaders themselves.
- The shaders belong to Lossless Scaling, by THS. CATui reads them from the player's own copy and never distributes them.

## Button icons

These packs are in `assets/inputs`. File names follow the [customization guide](../docs/mods.md).

### Kenney Input Prompts Pixel 16x

By [Kenney](https://www.kenney.nl). CC0; see [License.txt](kenney-input-prompts-pixel/License.txt). This is the default pack.

Changes: one row was added at the bottom of the tilemap.

- A wide Enter key (tiles 816 and 817), made from the pack's Backspace key and Enter arrow.
- Xbox (818) and PlayStation (819) home buttons, made from the pack's round button (12). The Nintendo home button (682) is the original.

### Kenney Input Prompts

By [Kenney](https://www.kenney.nl). CC0; see [License.txt](kenney-input-prompts/License.txt).

The icons are the "Double" size of [version 1.5A](https://opengameart.org/content/input-prompts). The PlayStation buttons come from [version 1.1](https://github.com/tanuki-billie/kenney-input-prompts).

Changes: only the icons CATui uses are included, and they were renamed. A dark outline and dark lettering were added so that they are readable on light themes. The PlayStation home button uses the pack's Nintendo one.

### Xelu's controller and key prompts

By Nicolae (Xelu) Berbece: https://thoseawesomeguys.com/prompts/. CC0; see [License.txt](xelu-prompts/License.txt).

Includes the light keyboard, Xbox Series, PS5 and Switch icons.

Changes: only the icons CATui uses are included, and they were renamed. The images are unmodified. The Xbox and PlayStation home buttons use the pack's Switch one.

## Services

### iiDB

By iiSU Network: https://iidb.iisu.network. A database of game artwork and sounds, accessed through its [developer API](https://iisu.network/wiki/iidb-developers/introduction). None of its content is distributed with CATui.

Players use their own API key, from https://accounts.iisu.network, set in Settings > System > Integrations. The key is sent only to the API, never to the file hosts, and is never written to a log.

- Catalog data: "Catalog data from iiDB (iisu.network), adapted from the Libretro Database, CC BY-SA 4.0".
- Artwork, logos and sounds belong to their authors and are not covered by that license. CATui stores them only in the player's own library and never shares or mirrors them.

See the iiDB [terms](https://iisu.network/terms) and [license](https://iisu.network/license).

### RetroAchievements

https://retroachievements.org. Achievements for classic games, accessed through rcheevos. Players connect their own account, in Settings > System > Integrations. The achievements and their pictures belong to their authors, and CATui only keeps a copy for the player.

### LaunchBox Games Database

https://gamesdb.launchbox-app.com. Logos and pictures for games that have none on iiDB. It has no API, so `catui_media` reads its website. It is off until the player turns it on, in Settings > System > Integrations.

None of its content is distributed with CATui. The artwork and logos belong to their authors, and CATui stores them only in the player's own library.

What each service receives is in the [privacy policy](../docs/privacy.md).

## Tools

CATui runs these programs and never links to them.

### FFmpeg

By the FFmpeg developers: https://ffmpeg.org. LGPL-2.1-or-later or GPL-2.0-or-later, depending on the build. Players install it from the store. CATui uses it to prepare videos and GIFs.

### GE-Proton

By GloriousEggroll: https://github.com/GloriousEggroll/proton-ge-custom. It runs Windows games on Linux. CATui downloads it from its own releases, and only when the player asks.

### Python

By the Python Software Foundation: https://www.python.org. PSF License 2.0. The Windows package includes an unmodified copy.

## References

No code was taken from these projects. They informed the liquid glass effect in `src/gfx/present.cpp`.

- [2D distance functions](https://iquilezles.org/articles/distfunctions2d/), by Inigo Quilez.
- [Prismal](https://github.com/styropyr0/Prismal), by Saurav Sajeev.
- [liquid-glass-sandbox](https://ricardious.github.io/liquid-glass-sandbox/how-it-works), by ricardious (MIT).
