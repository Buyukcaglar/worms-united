#!/bin/sh
# run.sh - a headless test run (development helper): tools/run.sh SECONDS [more worms_headless options]
cd "$(dirname "$0")/.." && S=$1 && shift && rm -rf out/frames && timeout $((S + 60)) build/worms_headless.exe --game-dir _references/DOS --user-dir out/user --seconds $S --dump out/frames --dump-every 1000 --verbose ${V:-1} --log out/run.log "$@" 2>&1 | tail -3
grep -v "ah=2c" out/run.log | cut -c1-170 | uniq -c | tail -${TAILN:-40}
ls out/frames 2>/dev/null | wc -l
