#!/bin/sh
# lst.sh - the disassembly of one recompiled function, from the comments in gen/ (development helper):
#   tools/lst.sh 4371a7 [module]
cd "$(dirname "$0")/.." && m=${2:-wrms} && f=$(grep -l "^void ${m}_$1(void)" gen/$m/*.c) && awk -v n="void ${m}_$1(void)" '$0==n{p=1;next} p&&/^void /{exit} p&&/^    \/\* [0-9a-f]+:/{sub(/^    \/\* /,"");sub(/ \*\/$/,"");print}' $f
