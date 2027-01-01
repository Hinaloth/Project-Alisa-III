#!/bin/sh
# Project Alisa III @VERSION@ - installer for Linux (x86-64).
#
# Compiles the game on this computer from your own Phantasy Star III ROM.
# The files it needs (source, compiler, SDL 3) follow this script in the
# same file. Nothing is downloaded and nothing needs root.
#
#   sh alisa3-@VERSION@-linux-installer.run              asks what it needs
#   ... --rom FILE --dir FOLDER [--import-save] --yes    asks nothing
#   ... --text                                           no windows, terminal only
set -u
umask 022

VERSION="@VERSION@"
PAYLOAD_LINE=@PAYLOAD_LINE@
PAYLOAD_SHA256="@PAYLOAD_SHA256@"
NAME="Project Alisa III"
ROM_SIZE=786432
ROM_SHA256=cb837a2b10b8d219d844a55d8ec25581a57152f5ee8361ab62389354170a21d5
WRONG_ROM="This is not the ROM the game needs. It must be Phantasy Star III: Generations of Doom, the USA/Europe release (CRC32 C6B42B0F), unmodified."

rom="" dir="" yes=0 text=0 import=0
while [ $# -gt 0 ]; do
    case $1 in
    --rom) rom=${2:?--rom needs a file}; shift ;;
    --dir) dir=${2:?--dir needs a folder}; shift ;;
    --yes) yes=1 ;;
    --text) text=1 ;;
    --import-save) import=1 ;;
    -h|--help) sed -n '2,12s/^# \{0,1\}//p' "$0"; exit 0 ;;
    *) echo "Unknown option: $1 (try --help)" >&2; exit 2 ;;
    esac
    shift
done

self=$(readlink -f "$0")
ui=text
if [ $text = 0 ] && [ $yes = 0 ] && [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    if command -v zenity >/dev/null 2>&1; then ui=zenity
    elif command -v kdialog >/dev/null 2>&1; then ui=kdialog
    fi
fi

# --- talking to the player ---------------------------------------------------

show_error() {
    case $ui in
    zenity) zenity --error --no-markup --width=420 --title="$NAME" --text="$1" 2>/dev/null ;;
    kdialog) kdialog --title "$NAME" --error "$1" 2>/dev/null ;;
    esac
    printf '\n%s\n' "$1" >&2
}
show_info() {
    case $ui in
    zenity) zenity --info --no-markup --width=420 --title="$NAME" --text="$1" 2>/dev/null ;;
    kdialog) kdialog --title "$NAME" --msgbox "$1" 2>/dev/null ;;
    esac
    printf '\n%s\n' "$1"
}
ask_yes() {   # question; yes by default
    case $ui in
    zenity) zenity --question --no-markup --width=420 --title="$NAME" --text="$1" 2>/dev/null ;;
    kdialog) kdialog --title "$NAME" --yesno "$1" 2>/dev/null ;;
    *) printf '%s [Y/n] ' "$1"; read -r a || a=n; case $a in [nN]*) return 1 ;; esac ;;
    esac
}
fail() { show_error "$1"; exit 1; }
cancelled() { echo "Cancelled. Nothing was installed."; exit 1; }
expand_home() {   # a typed ~/... and the quotes a dropped file comes with
    p=$1
    case $p in \'*\') p=${p#\'}; p=${p%\'} ;; \"*\") p=${p#\"}; p=${p%\"} ;; esac
    case $p in "~") p=$HOME ;; "~/"*) p=$HOME/${p#"~/"} ;; esac
    printf '%s' "$p"
}

# --- can this computer do it? ------------------------------------------------

[ "$(uname -s)" = Linux ] || fail "This installer is for Linux."
[ "$(uname -m)" = x86_64 ] || fail "This installer is for 64-bit Intel and AMD computers (x86-64). This one is $(uname -m)."
for tool in tar xz sha256sum tail find xargs mktemp; do
    command -v $tool >/dev/null 2>&1 || fail "The program \"$tool\" is missing. Install it with your system's package manager, then try again."
done
glibc=$(getconf GNU_LIBC_VERSION 2>/dev/null | sed 's/.* //')
case $glibc in
"") fail "The game needs a system based on glibc. This one uses something else." ;;
esac
if [ "${glibc%%.*}" -lt 2 ] || { [ "${glibc%%.*}" = 2 ] && [ "$(echo "$glibc" | cut -d. -f2)" -lt 34 ]; }; then
    fail "This system is too old: the game needs glibc 2.34 or newer (Ubuntu 22.04, Debian 12, Fedora 35), and this one has $glibc."
fi

# --- the ROM -----------------------------------------------------------------

# 0 good (or an .smd copy, checked in full before compiling), 1 wrong
rom_looks_right() {
    size=$(wc -c < "$1") || return 1
    if [ "$size" -eq $ROM_SIZE ]; then
        [ "$(sha256sum < "$1" | cut -d' ' -f1)" = $ROM_SHA256 ]
    else
        [ "$size" -eq $((ROM_SIZE + 512)) ]
    fi
}

if [ $yes = 1 ]; then
    [ -n "$rom" ] && [ -n "$dir" ] || fail "--yes needs --rom and --dir."
fi
if [ $yes = 0 ] && [ $ui = text ]; then
    cat <<T

$NAME $VERSION

This compiles the game on your computer from your own copy of Phantasy
Star III (Mega Drive / Genesis, USA/Europe release). You need its ROM file
(.bin, .md, .gen or .smd).
T
fi
while :; do
    if [ -z "$rom" ]; then
        case $ui in
        zenity) rom=$(zenity --file-selection --title="Choose your Phantasy Star III ROM (USA/Europe)" \
                    --file-filter="Mega Drive ROMs | *.bin *.md *.gen *.smd *.BIN *.MD *.GEN *.SMD" \
                    --file-filter="All files | *" 2>/dev/null) || cancelled ;;
        kdialog) rom=$(kdialog --title "Choose your Phantasy Star III ROM (USA/Europe)" \
                    --getopenfilename "$HOME" "Mega Drive ROMs (*.bin *.md *.gen *.smd)" 2>/dev/null) || cancelled ;;
        *) printf '\nROM file: '; read -r rom || cancelled; [ -n "$rom" ] || cancelled ;;
        esac
    fi
    rom=$(expand_home "$rom")
    if [ ! -f "$rom" ] || [ ! -r "$rom" ]; then
        problem="This file can't be read: $rom"
    elif rom_looks_right "$rom"; then
        break
    else
        problem=$WRONG_ROM
    fi
    [ $yes = 1 ] && fail "$problem"
    show_error "$problem"
    rom=""
done
rom=$(readlink -f "$rom")

# --- the folder --------------------------------------------------------------

default_dir="$HOME/Games/$NAME"
while :; do
    if [ -z "$dir" ]; then
        case $ui in
        zenity) dir=$(zenity --entry --width=520 --title="$NAME" --text="Install the game in this folder:" \
                    --entry-text="$default_dir" 2>/dev/null) || cancelled ;;
        kdialog) dir=$(kdialog --title "$NAME" --inputbox "Install the game in this folder:" "$default_dir" 2>/dev/null) || cancelled ;;
        *) printf 'Install in [%s]: ' "$default_dir"; read -r dir || cancelled ;;
        esac
        [ -n "$dir" ] || dir=$default_dir
    fi
    dir=$(expand_home "$dir")
    case $dir in /*) ;; *) dir=$PWD/$dir ;; esac
    problem=""
    if ! mkdir -p "$dir" 2>/dev/null || [ ! -w "$dir" ]; then
        problem="The game can't be installed there, because your account can't write to it: $dir"
    elif [ ! -f "$dir/alisa3" ] && [ -n "$(ls -A "$dir" | grep -vx install.log)" ] && [ ! -f "$dir/alisa3.srm" ] && [ ! -d "$dir/save" ]; then
        problem="That folder already has other files in it. Choose an empty or new folder: $dir"
    elif [ "$(df -Pk "$dir" | awk 'NR==2 {print $4}')" -lt @NEED_KB@ ]; then
        problem="There is not enough room there. The game takes about 6 MB, but compiling it needs @NEED_MB@ MB for a moment."
    fi
    [ -z "$problem" ] && break
    [ $yes = 1 ] && fail "$problem"
    show_error "$problem"
    dir=""
done
dir=$(readlink -f "$dir")

# --- an existing save next to the ROM ----------------------------------------

save="${rom%.*}.srm"
if [ -f "$save" ] && [ ! -f "$dir/alisa3.srm" ] && [ ! -d "$dir/save" ]; then
    if [ $yes = 0 ]; then
        ask_yes "There is a save next to your ROM ($(basename "$save")). Copy it into the game? The original stays as it is." && import=1
    fi
else
    import=0
fi

# --- compile -----------------------------------------------------------------

work=$(mktemp -d "$dir/.build-XXXXXX") || fail "Could not make a temporary folder in $dir."
log="$dir/install.log"
: > "$log"
cleanup() {
    case $work in "$dir"/.build-??????) rm -rf "$work" ;; esac
}
trap cleanup EXIT
trap 'exit 1' INT TERM HUP

build() {   # prints "percent" and "# message" lines, as zenity's progress wants
    echo "# Unpacking the compiler..."; echo 1
    tail -n +$PAYLOAD_LINE "$self" > "$work/payload.tar.xz" || return 1
    [ "$(sha256sum < "$work/payload.tar.xz" | cut -d' ' -f1)" = "$PAYLOAD_SHA256" ] || return 4
    tar -xJf "$work/payload.tar.xz" -C "$work" >> "$log" 2>&1 || return 1
    echo "# Checking your ROM..."; echo 20
    ( cd "$work" && ZIG_GLOBAL_CACHE_DIR=$work/cache ZIG_LOCAL_CACHE_DIR=$work/cache \
        zig/zig cc -target x86_64-linux-gnu.2.34 -O2 game/installer/romcheck.c -o romcheck ) >> "$log" 2>&1 || return 1
    "$work/romcheck" "$rom" "$work/game/src/rom.bin" || return $?
    echo "# Compiling the game..."; echo 35
    { sh "$work/game/installer/linux/build_game.sh" "$work" 2>> "$log"; echo "EXIT $?"; } |
    while read -r word value; do
        case $word in
        PROGRESS) echo $((35 + value * 60 / 100)) ;;
        EXIT) echo "$value" > "$work/exit" ;;
        esac
    done
    [ "$(cat "$work/exit")" = 0 ] && [ -x "$work/alisa3" ] || return 1
    # Does it start here? (--info prints which ROM is inside and stops)
    cp "$work/sdl/libSDL3.so.0" "$work/libSDL3.so.0" || return 1
    "$work/alisa3" --info >> "$log" 2>&1 || return 1
    echo "# Finishing..."; echo 98
}

run_build() { build; echo $? > "$work/result"; }
case $ui in
zenity)
    run_build | zenity --progress --width=420 --title="$NAME" --text="Starting..." --auto-close --no-cancel 2>/dev/null ;;
*)
    echo
    run_build | while read -r line; do
        case $line in "# "*) printf '%s\n' "${line#\# }" ;; esac
    done ;;
esac
result=$(cat "$work/result" 2>/dev/null || echo 1)
case $result in
0) ;;
3) rm -f "$log"; fail "$WRONG_ROM" ;;
4) rm -f "$log"; fail "This installer file is damaged. Download it again." ;;
*) fail "The game could not be compiled. What went wrong is in this file: $log" ;;
esac

# --- put it in place ---------------------------------------------------------

put() { cp "$1" "$2.new" && mv -f "$2.new" "$2"; }
{
    put "$work/alisa3" "$dir/alisa3" &&
    put "$work/libSDL3.so.0" "$dir/libSDL3.so.0" &&
    put "$work/game/installer/alisa3.png" "$dir/alisa3.png" &&
    put "$work/game/installer/linux/uninstall.sh" "$dir/uninstall.sh" &&
    put "$work/game/installer/READ ME.txt" "$dir/READ ME.txt" &&
    mkdir -p "$dir/licences" &&
    cp "$work"/licences/* "$dir/licences/" &&
    chmod 755 "$dir/alisa3" "$dir/uninstall.sh"
} >> "$log" 2>&1 || fail "The game was compiled but could not be copied to $dir. Is the game still running?"

notes=""
if [ $import = 1 ] && cp "$save" "$dir/alisa3.srm"; then
    chmod u+w "$dir/alisa3.srm"
    notes="$notes
Your save was copied in."
fi

# The menu entry. In Exec, \ " \$ and \` are escaped inside quotes, and % doubled.
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
exec_path=$(printf '%s' "$dir/alisa3" | sed 's/[\\"$`]/\\\\&/g; s/%/%%/g')
if mkdir -p "$apps" 2>/dev/null && cat > "$apps/project-alisa-iii.desktop" 2>/dev/null <<T
[Desktop Entry]
Type=Application
Name=$NAME
Comment=Phantasy Star III, rebuilt from your own ROM
Exec="$exec_path"
Icon=$dir/alisa3.png
Terminal=false
Categories=Game;RolePlaying;
T
then
    where="Start it from your applications menu, or run: $dir/alisa3"
else
    where="Start it with: $dir/alisa3"
fi
rm -f "$log"

show_info "$NAME $VERSION is installed.
$where
$notes
The program contains your ROM, so never share it."
exit 0
