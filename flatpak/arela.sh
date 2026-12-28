#!/bin/sh
# The Flatpak command. The game starts through its own Arela.sh, for the program inside is named Arela in a
# Development package and Arela-Linux-Shipping in the Shipping one. /app is read-only, and flatpak's $HOME is a
# fresh folder every run while the game saves in $HOME/.config/Epic/Arela/Saved: -UserDir sends Saved to the
# app's own config folder, ~/.var/app/io.github.dvilelaf.Arela/config/arela/Saved, which stays.
# 2>/dev/null hides Arela.sh's chmod of the program, which cannot work in /app; take it out to see the game's
# own messages on the terminal (its log is in Saved/Logs anyway).
exec /app/Arela.sh -UserDir="${XDG_CONFIG_HOME:-$HOME/.config}/arela" "$@" 2>/dev/null
