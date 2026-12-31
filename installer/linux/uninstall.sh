#!/bin/sh
# Removes Project Alisa III from the folder this script is in. Saves
# (alisa3.srm), settings (settings.cfg) and anything else of yours stay.
dir=$(dirname "$(readlink -f "$0")")
if [ "${1:-}" != --yes ]; then
    printf 'Remove Project Alisa III from %s? Your saves and settings stay. [y/N] ' "$dir"
    read -r answer
    case $answer in [yY]*) ;; *) echo "Nothing was removed."; exit 1 ;; esac
fi
entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/project-alisa-iii.desktop"
if [ -f "$entry" ] && grep -qF "Icon=$dir/alisa3.png" "$entry"; then
    rm -f "$entry"
fi
rm -f "$dir/alisa3" "$dir/libSDL3.so.0" "$dir/alisa3.png" "$dir/READ ME.txt" \
      "$dir/licences/SDL3.txt" "$dir/licences/Zig.txt" "$dir/uninstall.sh"
rmdir "$dir/licences" 2>/dev/null
rmdir "$dir" 2>/dev/null
if [ -d "$dir" ]; then
    echo "Removed. Your saves and settings are still in $dir."
else
    echo "Removed."
fi
