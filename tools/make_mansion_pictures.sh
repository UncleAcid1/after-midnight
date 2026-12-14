#!/bin/bash
# Makes the bundled mansion pictures (extras/Mansion Pictures/<mansion>.jpg) for the mansion
# chooser: the first room of each of the game's mansions and of each bundled custom mansion,
# taken by the game itself (MMMansionPictures.c). Run on Linux or a Mac from the repository's
# top folder after building (build/MidnightMansionHD):
#
#   tools/make_mansion_pictures.sh [only-missing]
#
# On Linux without a screen it uses Xvfb (xvfb-run). Each mansion is one short run of the game.

set -u
cd "$(dirname "$0")/.." || exit 1
GAME="$PWD/build/MidnightMansionHD"
[ -x "$GAME" ] || GAME="$PWD/build/MidnightMansionHD.app/Contents/MacOS/MidnightMansionHD"
RES="${MM_RESOURCES_DIR:-$PWD/original/Midnight Mansion HD.app/Contents/Resources}"
OUT="$PWD/extras/Mansion Pictures"
ONLY_MISSING="${1:-}"
HOMEDIR="$(mktemp -d)"
mkdir -p "$OUT"

run() {         # run <what> <value> <picture name>
    if [ -n "$ONLY_MISSING" ] && [ -f "$OUT/$3.jpg" ]; then
        return
    fi
    echo "== $3"
    local prefix=()
    if [ "$(uname)" = "Linux" ] && [ -z "${DISPLAY:-}" ]; then
        prefix=(xvfb-run -a -s "-screen 0 1280x960x24")
    fi
    for try in 1 2; do          # (a game that loses the focus pauses: once more)
        env HOME="$HOMEDIR" MM_RESOURCES_DIR="$RES" MM_DEBUG_PROFILE=Pictures \
            MM_DEBUG_MANSION_PICTURES="$OUT" MM_DEBUG_QUIT_AFTER_PICTURE=1 "$1=$2" \
            timeout -s KILL 60 "${prefix[@]}" "$GAME" > "$HOMEDIR/run.log" 2>&1
        grep "Mansion picture" "$HOMEDIR/run.log" && return
    done
    echo "   (no picture)"
    tail -4 "$HOMEDIR/run.log"
}

names=("Hint House" "Falcon Manor" "Nightmare Mansion" "Knight Mansion" "Tomb of Princes"
       "House of Baron Garneau" "Castle Doom" "Cathedral Towers" "The Great Escape"
       "Chateau de Medusa" "Spider Palace")
for n in "${!names[@]}"; do
    run MM_DEBUG_AUTOSTART "$n" "${names[$n]}"
done
for path in "$PWD/extras/Custom Mansions"/*; do
    name="$(basename "$path")"
    case "$name" in
        *.zip|*.ZIP) name="${name%.*}" ;;
        *) [ -d "$path" ] || continue ;;        # (a README)
    esac
    run MM_DEBUG_CUSTOM "$name" "$(printf '%s' "$name" | tr '/\\:' '___')"
done
rm -rf "$HOMEDIR"
du -sh "$OUT"
