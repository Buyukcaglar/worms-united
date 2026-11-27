#!/bin/sh
# deploy_private.sh - put the current build and the full game into the private, ready-to-play folder (never
# published): Worms64.exe, and beside it the folder GAMEDATA with all the original game files, which the
# program reads them from.  What is there already and unchanged is left; the Save folder and Worms64.ini of
# that copy are not touched.
#
#   tools/deploy_private.sh [DIR]      default: $USERPROFILE/OneDrive/Games/Windows/Worms
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="${1:-$USERPROFILE/OneDrive/Games/Windows/Worms}"
G="$ROOT/_references/DOS"
[ -f "$G/WORMS.GOG" ] || python "$ROOT/tools/cd_image.py" join
mkdir -p "$DIR/GAMEDATA"
cp -pu "$ROOT/build/Worms64.exe" "$DIR/"
cp -pu "$ROOT/LICENSE" "$DIR/LICENSE.txt"
# all of the original installation, except the CD image's parts (this repository's way of storing it)
(cd "$G" && for f in * ; do
    case "$f" in WORMS.GOG.[0-9]*|WORMS.GOG.sha256) continue ;; esac
    cp -pRu "$f" "$DIR/GAMEDATA/"
done)
echo "deployed to $DIR"
