"""The CD image _references/DOS/WORMS.GOG (135 MB) is over GitHub's 100 MB file limit, so the repository
keeps it in parts (WORMS.GOG.001, .002, ...) and ignores the image itself.

    python tools/cd_image.py join     after a clone: put the parts together again (checked by SHA-256)
    python tools/cd_image.py split    after replacing the image: write the parts and the checksum
"""
import hashlib
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE = os.path.join(ROOT, "_references", "DOS", "WORMS.GOG")
PART = 64 << 20


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def parts():
    n = 1
    while os.path.exists(f"{IMAGE}.{n:03d}"):
        yield f"{IMAGE}.{n:03d}"
        n += 1


def split():
    for p in list(parts()):
        os.remove(p)
    n = 0
    with open(IMAGE, "rb") as f:
        for block in iter(lambda: f.read(PART), b""):
            n += 1
            with open(f"{IMAGE}.{n:03d}", "wb") as out:
                out.write(block)
    with open(IMAGE + ".sha256", "w", newline="\n") as f:
        f.write(sha256(IMAGE) + "\n")
    print(f"{n} parts written")


def join():
    with open(IMAGE + ".sha256") as f:
        want = f.read().strip()
    if os.path.exists(IMAGE) and sha256(IMAGE) == want:
        print("WORMS.GOG is already complete")
        return
    with open(IMAGE, "wb") as out:
        for p in parts():
            with open(p, "rb") as f:
                out.write(f.read())
    if sha256(IMAGE) != want:
        sys.exit("WORMS.GOG does not match its checksum: a part is missing or damaged")
    print("WORMS.GOG written")


if __name__ == "__main__":
    if len(sys.argv) != 2 or sys.argv[1] not in ("split", "join"):
        sys.exit(__doc__)
    {"split": split, "join": join}[sys.argv[1]]()
