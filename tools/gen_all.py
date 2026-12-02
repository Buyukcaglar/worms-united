"""Regenerate the C code of every recompiled program into gen/ (see tools/recomp.py).

    python tools/gen_all.py [--game-dir DIR] [module ...]

DIR is the installed game (default: _references/DOS): the folder with BIN/WRMS.EXE and the CD image
WORMS.GOG (the GOG.com release), or the Steam release's folder steamapps/common/Worms (worms.bin, and the game in
DriveC/WORMS) or its DriveC/WORMS.  The video player PLAY.EXE is on the CD only; it is read out of the image (tools/iso.py) into
build/cd/FMV first.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from iso import Iso  # noqa: E402

MODULES = [
    # the game (installed folder).  Hooked for the wide view (src/game/wide.c): the frame function, the layers and
    # their composer, the copy of the playfield to the screen, and the frame's steps that draw at fixed places
    ("BIN/WRMS.EXE", "wrms", "--hook", "4052d1,406d51,4302cc,4371a7,"
     "40118a,401fc8,403c99,403f55,404a32,404c24,4050fc,4051c1,40115c,410593,417f59,43761f,4026f3,4025a1,401dc5,4069a1,"
     "432cf0,4375a1,"   # the scaled composer and object drawer, for the zoom at a higher resolution (hdzoom.c)
     "417dac,417ce5"),  # the pointer: drawn by the runtime instead, ahead of the game (wide.c)
    ("FMV/PLAY.EXE", "play"),      # the video player (CD image)
]
CD_IMAGES = ("WORMS.GOG", "WORMS.ISO", "WORMS.BIN", "WORMS.IMG")


def find(folder, name):
    """the file `name` ("BIN/WRMS.EXE") below `folder`, whatever the case of its components"""
    path = folder
    for part in name.split("/"):
        hit = [n for n in os.listdir(path) if n.upper() == part.upper()] if os.path.isdir(path) else []
        if not hit:
            return None
        path = os.path.join(path, hit[0])
    return path


def dirs(game):
    """(the game as installed, the folder of the CD image) for the folder `game` (as src/game/game.c finds them)"""
    has_image = lambda d: any(find(d, i) for i in CD_IMAGES)
    if find(game, "BIN/WRMS.EXE") and has_image(game):
        return game, game
    steam = find(game, "DriveC/WORMS")
    if steam and find(steam, "BIN/WRMS.EXE") and has_image(game):
        return steam, game
    top = os.path.dirname(os.path.dirname(os.path.abspath(game)))
    if os.path.basename(os.path.dirname(os.path.abspath(game))).upper() == "DRIVEC" and has_image(top):
        return game, top
    return game, game


def from_cd(cd, name):
    out = os.path.join(ROOT, "build", "cd", *name.split("/"))
    if os.path.exists(out):
        return out
    for image in CD_IMAGES:
        path = find(cd, image)
        if path:
            iso = Iso(path)
            for p, r in iso.walk():
                if p.upper() == name:
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    with open(out, "wb") as f:
                        f.write(iso.read(r["lba"], r["size"]))
                    return out
    return None


if __name__ == "__main__":
    args = sys.argv[1:]
    game = os.path.join(ROOT, "_references", "DOS")
    if "--game-dir" in args:
        i = args.index("--game-dir")
        game = args[i + 1]
        del args[i:i + 2]
    only = set(args)
    installed, cd = dirs(game)
    for exe, prefix, *extra in MODULES:
        if only and prefix not in only:
            continue
        path = find(installed, exe) or from_cd(cd, exe)
        if path is None:
            sys.exit(f"{exe} was not found in {game} (nor on its CD image)")
        # not isolated (-I): Capstone is often installed with "pip install --user", which -I would not see
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "recomp.py"),
                               path, prefix, os.path.join(ROOT, "gen", prefix)] + extra)
