#!/bin/sh
# b.sh - build from Git Bash (development helper): tools/b.sh [target]
cd "$(dirname "$0")/.." && MSYS_NO_PATHCONV=1 cmd.exe /c ".\build.cmd $*" 2>&1 | grep -v "^\[.*Building C object\|^$" | tail -${TAILN:-15}
