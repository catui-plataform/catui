#!/usr/bin/env bash
# Compiles our Vulkan shader to a header. Only needed after changing it. Requires glslangValidator.    scripts/shader.sh
cd "$(dirname "$0")/../src/gfx" && out="$(mktemp)" && glslangValidator -V --target-env vulkan1.1 -g0 -o "$out" frame_gen_sizes.comp >/dev/null &&
    { echo "// made by scripts/shader.sh from frame_gen_sizes.comp"; od -An -v -tx4 "$out" | sed 's/ \([0-9a-f]\{8\}\)/ 0x\1,/g'; } > frame_gen_sizes.inc
rm -f "$out"
