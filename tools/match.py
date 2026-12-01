"""Development helper: a headless run that clicks through the menus into a match, on the virtual clock (repeatable).

    python tools/match.py SECONDS [more worms_headless options]       env EXTRA="ms:event,..." adds events

The menu is up 4 s after the start; "Play game", the first two teams and "Start" are clicked; the film runs;
the landscape is accepted with a click.  The match starts at about 45 s.  Frames: out/frames (every EVERY ms,
default 1000), log: out/run.log (LOG); EXE names another build of the runner (tools/tr.sh: the tracing one)."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ev = []
t = 5000


def move(dx, dy):
    """the pointer by dx, dy pixels, in steps small enough for the game not to accelerate them"""
    global t
    while dx or dy:
        sx = max(-8, min(8, dx))
        sy = max(-8, min(8, dy))
        ev.append(f"{t}:rel@{sx};{sy}")
        dx -= sx
        dy -= sy
        t += 60


def click(wait=1500):
    global t
    ev.append(f"{t}:click@0;0")
    t += wait


def home():
    move(-400, -250)


home(); move(160, 52); click(2500)            # PLAY GAME
home(); move(30, 46); click(800)              # 1 UP
home(); move(30, 58); click(800)              # 2 UP
home(); move(193, 152); click(2000)           # START
t = 38000
for k in range(8):                            # the film, then the landscape: a click accepts it
    ev.append(f"{t}:click@0;0")
    t += 1500
if os.environ.get("EXTRA"):
    ev.append(os.environ["EXTRA"])
secs = sys.argv[1]
frames = os.path.join(ROOT, "out", "frames")
if os.path.isdir(frames):
    for f in os.listdir(frames):
        os.remove(os.path.join(frames, f))
cmd = [os.path.join(ROOT, os.environ.get("EXE", "build/worms_headless.exe")), "--game-dir", "_references/DOS", "--user-dir", "out/user",
       "--seconds", secs, "--dump", "out/frames", "--dump-every", os.environ.get("EVERY", "1000"), "--verbose",
       os.environ.get("V", "1"), "--log", os.environ.get("LOG", "out/run.log"), "--no-intro", "--virtual-time", "400",
       "--input", ",".join(ev)] + sys.argv[2:]
r = subprocess.run(cmd, cwd=ROOT, stderr=subprocess.PIPE, text=True)
print(r.stderr.strip().splitlines()[-1] if r.stderr.strip() else f"exit {r.returncode}")
