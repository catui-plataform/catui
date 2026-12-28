#!/usr/bin/env bash
# Builds CATui and installs its launcher, icon and the `catui` command for the current user.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
"$root/platforms/linux/build.sh"
program="${CATUI_OUT:-$root/dist/CATui-linux}/catui"  # updates itself, unlike the one in build
apps="$HOME/.local/share/applications"
icons="$HOME/.local/share/icons/hicolor"
mkdir -p "$apps" "$HOME/.local/bin"
rm -f "$HOME/.local/bin/catui2" "$apps/catui2.desktop"  # old names
ln -sf "$program" "$HOME/.local/bin/catui"
rm -f "$icons"/*/apps/catui-*.png  # old icons
name="catui-$(md5sum < "$root/assets/icon/catui-512.png" | head -c 8)"  # use a new name when the icon changes, since docks cache them by name
for n in 16 24 32 48 64 128 256 512; do
    install -Dm644 "$root/assets/icon/catui-$n.png" "$icons/${n}x$n/apps/$name.png"
done
cat > "$apps/catui.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=CATui
GenericName=Game Library
Comment=All your games in one place
Exec=$program
Icon=$name
Terminal=false
StartupNotify=true
StartupWMClass=catui
Categories=Game;Emulator;
Keywords=games;emulator;retro;libretro;jogos;
Actions=other;

[Desktop Action other]
Name=Another window
Name[pt_BR]=Outra janela
Exec=$program other
EOF
# Launchers focus the existing window, so the second one needs its own entry.
cat > "$apps/catui-other.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=CATui (another window)
Name[pt_BR]=CATui (outra janela)
Comment=Another profile at the same time
Comment[pt_BR]=Outro perfil ao mesmo tempo
Exec=$program other
Icon=$name
Terminal=false
StartupNotify=true
StartupWMClass=catui-other
Categories=Game;Emulator;
EOF
update-desktop-database "$apps" 2>/dev/null || true
gtk-update-icon-cache -qtf "$icons" 2>/dev/null || true
echo "installed: CATui"
