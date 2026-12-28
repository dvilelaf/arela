#!/bin/sh
# Puts Arela in the menu of your desktop, only for you. ./add-to-menu.sh remove takes it out.
here=$(dirname "$(readlink -f "$0")")
data=${XDG_DATA_HOME:-$HOME/.local/share}
entry=$data/applications/arela.desktop
icon=$data/icons/hicolor/scalable/apps/arela.svg
if [ "$1" = remove ]; then
  rm -f "$entry" "$icon"
  exit
fi
mkdir -p "$(dirname "$entry")" "$(dirname "$icon")"
cp "$here/arela.svg" "$icon"
cat > "$entry" <<END
[Desktop Entry]
Type=Application
Name=Arela
Comment=Fly along the coast of Galicia
Comment[gl]=Voa pola costa de Galicia
Comment[es]=Vuela por la costa de Galicia
Exec="$here/Arela.sh"
Icon=arela
Terminal=false
Categories=Game;Simulation;
END
echo "Arela is in the menu. If you move this folder, run this again."
