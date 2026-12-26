#!/usr/bin/env bash
# Compiler launcher used by CMake. Limits the number of compilers running on the whole machine, even with
# several builds at the same time.
# ORBIT_BUILD_SLOTS=n sets the limit (default 4). With less than 4 GB of free memory only one can run.
command -v flock >/dev/null || exec nice -n 19 "$@"
n=${ORBIT_BUILD_SLOTS:-4}
dir=${XDG_RUNTIME_DIR:-/tmp}
while :; do
    free_kb=0
    while read -r k v _; do [ "$k" = MemAvailable: ] && { free_kb=$v; break; }; done < /proc/meminfo
    for ((i = 0; i < n; i++)); do
        [ "$i" -gt 0 ] && [ "$free_kb" -lt 4000000 ] && break
        exec 8>"$dir/orbit-build-$i.lock"
        flock -n 8 && exec nice -n 19 "$@"  # the lock is released when the compiler exits
    done
    sleep 0.2
done
