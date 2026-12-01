#!/bin/sh
# tr.sh - tools/match.py with the tracing build (development helper; build it with build-trace.cmd):
#   RT_WATCH_FN=4371a7 [RT_WATCH_N=6] RT_WATCH_MEM=lo-hi tools/tr.sh SECONDS [options]      log: out/trace.log
# RT_WATCH_FN logs the callers of a function, RT_WATCH_MEM every two seconds who wrote to that memory range;
# the trace also lists who wrote to the screen.
cd "$(dirname "$0")/.." && EXE=build-trace/worms_headless.exe LOG=out/trace.log python tools/match.py "$@"
