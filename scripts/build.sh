#!/usr/bin/env bash
# Builds CATui:   scripts/build.sh [folder, default build]
# Runs a single build at a time with low priority, and limits it to 4 cores and 8 GB without swap, so the desktop
# stays responsive.
# CATUI_BUILD_SLOTS=n sets the number of cores.
set -o pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
dir="${1:-$root/build}"
n=${CATUI_BUILD_SLOTS:-4}
export ORBIT_BUILD_SLOTS=${ORBIT_BUILD_SLOTS:-$n}  # used by build-slot.sh
if command -v flock >/dev/null; then exec 9>"${XDG_RUNTIME_DIR:-/tmp}/orbit-build.lock"; flock 9; fi
cmake -S "$root" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null || exit 1
# Files truncated by a crash look up to date to ninja.
find "$dir" -type f \( -name '*.o' -o -name '*.a' \) -size 0 -delete
# Same for ninja's own database. If it's damaged, everything is rebuilt every time.
case "$(ninja -C "$dir" -n 2>&1)" in *"premature end of file"*) rm -f "$dir/.ninja_deps" ;; esac
run=(nice -n 19 ninja -C "$dir" -j "$n")
command -v ionice >/dev/null && run=(ionice -c3 "${run[@]}")
if command -v systemd-run >/dev/null && systemd-run --user --scope -q true 2>/dev/null; then
    run=(systemd-run --user --scope -q -p CPUWeight=10 -p "CPUQuota=$((n * 100))%" -p MemoryHigh=6G -p MemoryMax=8G -p MemorySwapMax=0 "${run[@]}")
fi
[ -n "${CATUI_TARGETS:-}" ] && run+=($CATUI_TARGETS)
"${run[@]}" 9>&-
