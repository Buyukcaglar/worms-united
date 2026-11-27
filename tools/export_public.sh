#!/bin/sh
# export_public.sh - copy the publishable part of this repository into DIR (a checkout of the public
# "worms-united" repository): every tracked file except the original game files (_references/) and the code
# generated from them (gen/), which are Team17's and must not be published.  The public repository has its own
# README.md and .gitignore (public/ here holds them) and its own history.
#
#   tools/export_public.sh DIR
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="$1"
[ -n "$DIR" ] || { echo "usage: tools/export_public.sh DIR"; exit 2; }
mkdir -p "$DIR"
cd "$ROOT"
# what an earlier export left that is no longer here
if [ -d "$DIR/.git" ]; then
    (cd "$DIR" && git ls-files) | while IFS= read -r f; do
        case "$f" in README.md|.gitignore|screenshots/*|.github/*) continue ;; esac
        git ls-files --error-unmatch "$f" >/dev/null 2>&1 || rm -f "$DIR/$f"
    done
fi
git ls-files | grep -v -e '^_references/' -e '^gen/' -e '^public/' -e '^README\.md$' -e '^\.gitignore$' |
    while IFS= read -r f; do
        mkdir -p "$DIR/$(dirname "$f")"
        cp -p "$f" "$DIR/$f"
    done
cp -p public/README.md public/.gitignore "$DIR/"
# the installer workflow is under public/ so that it never runs in this repository
mkdir -p "$DIR/.github"
cp -pR public/.github/. "$DIR/.github/"
if ls public/screenshots/*.png >/dev/null 2>&1; then
    mkdir -p "$DIR/screenshots"
    cp -p public/screenshots/*.png "$DIR/screenshots/"
fi
# nothing of the game may have come along
if find "$DIR" -path "$DIR/.git" -prune -o -type f \( -iname '*.exe' -o -iname '*.gog*' -o -iname '*.ogg' -o -iname '*.avi' \) -print | grep -q .; then
    echo "game files in the export: stop"; exit 1
fi
[ ! -e "$DIR/gen" ] && [ ! -e "$DIR/_references" ] || { echo "gen/ or _references/ in the export: stop"; exit 1; }
echo "exported to $DIR"
