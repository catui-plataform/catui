#!/usr/bin/env bash
# Checks that the portable package runs on this distribution, in a virtual display.
#   platforms/linux/test.sh folder [picture.png]
#   platforms/linux/test.sh --setup      installs what it needs. Only for containers, run as root
set -euo pipefail
. /etc/os-release
if [ "${1:-}" = --setup ]; then
    case " $ID ${ID_LIKE:-} " in
        *" debian "*)
            export DEBIAN_FRONTEND=noninteractive
            apt-get -q update
            apt-get install -y -q --no-install-recommends ca-certificates python3 unzip xvfb libegl1 libgl1 libgl1-mesa-dri libx11-xcb1 libxcomposite1 \
                libxcursor1 libxdamage1 libxi6 libxkbcommon0 libxrandr2 libxcb-composite0 libxcb-dri3-0 ;;
        *" fedora "*)
            dnf -q -y install python3 unzip xorg-x11-server-Xvfb mesa-dri-drivers mesa-libEGL mesa-libGL libX11-xcb libXcomposite libXcursor libXdamage \
                libXi libXrandr libxcb libxkbcommon ;;
        *" suse "*)
            zypper -q -n install python3 ca-certificates-mozilla unzip xorg-x11-server-Xvfb Mesa-dri Mesa-libEGL1 Mesa-libGL1 libX11-xcb1 libXcomposite1 \
                libXcursor1 libXdamage1 libXi6 libXrandr2 libxcb-composite0 libxcb-dri3-0 libxkbcommon0 ;;
        *" arch "*)
            pacman -Syu --noconfirm --needed python unzip xorg-server-xvfb mesa libglvnd libx11 libxcomposite libxcursor libxdamage libxi libxrandr \
                libxcb libxkbcommon ;;
        *) echo "platforms/linux/test.sh: unknown distribution $ID" >&2; exit 1 ;;
    esac
    exit
fi

app="$(cd "$1" && pwd)" picture="${2:-}"
tmp="$(mktemp -d)" display=
trap '[ -z "$display" ] || kill "$display" 2>/dev/null || true; rm -rf -- "$tmp"' EXIT
export HOME="$tmp" XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_RUNTIME_DIR="$tmp" SDL_AUDIO_DRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
fail() { echo "$PRETTY_NAME: $1" >&2; exit 1; }

for file in catui catui_media catui_party libcatui_guard.so; do
    missing="$(ldd "$app/$file" 2>&1 | grep -E "not found|not a dynamic" || true)"
    [ -z "$missing" ] || fail "$file: $missing"
done
"$app/catui" shot "$tmp/shot.png" 1280x720 home 1 || fail "the interface was not drawn"
[ -s "$tmp/shot.png" ] || fail "the interface was not drawn"
"$app/catui_media" file https://github.com/robots.txt "$tmp/robots.txt" || fail "no secure connection"
[ -s "$tmp/robots.txt" ] || fail "nothing was downloaded"
Xvfb -displayfd 3 -screen 0 1280x720x24 -nolisten tcp 3>"$tmp/display" 2>"$tmp/xvfb.log" & display=$!
for _ in $(seq 100); do [ -s "$tmp/display" ] && break; sleep 0.1; done
[ -s "$tmp/display" ] || fail "no virtual display: $(tail -3 "$tmp/xvfb.log")"
export DISPLAY=":$(cat "$tmp/display")" SDL_VIDEO_DRIVER=x11
timeout 60 "$app/catui" window "$tmp/window.png" 1 right 1 || fail "the window did not open"
[ -s "$tmp/window.png" ] || fail "the window did not open"
[ -z "$picture" ] || cp "$tmp/window.png" "$picture"
echo "$PRETTY_NAME: ok"
