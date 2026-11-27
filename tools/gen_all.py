"""Regenerate the C code of every recompiled program into gen/ (see tools/recomp.py).

    python tools/gen_all.py [--game-dir DIR] [module ...]

DIR is the installed game (default: _references/DOS): the folder with BIN/WRMS.EXE and the CD image
WORMS.GOG.  The video player PLAY.EXE is on the CD only; it is read out of the image (tools/iso.py) into
build/cd/FMV first.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from iso import Iso  # noqa: E402

MODULES = [
    ("BIN/WRMS.EXE", "wrms"),      # the game (installed folder)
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


def from_cd(game, name):
    out = os.path.join(ROOT, "build", "cd", *name.split("/"))
    if os.path.exists(out):
        return out
    for image in CD_IMAGES:
        path = find(game, image)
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
    for exe, prefix, *extra in MODULES:
        if only and prefix not in only:
            continue
        path = find(game, exe) or from_cd(game, exe)
        if path is None:
            sys.exit(f"{exe} was not found in {game} (nor on its CD image)")
        # not isolated (-I): Capstone is often installed with "pip install --user", which -I would not see
        subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "recomp.py"),
                               path, prefix, os.path.join(ROOT, "gen", prefix)] + extra)
