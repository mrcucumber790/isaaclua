#!/bin/sh
# Profile of the interpreter and the binding layer for build.sh (tools/lua.profdata): the host test, built with counters, plays
# folders of mods. The counters are per source function, so a profile made on a computer serves the aarch64 build; a function
# changed since is only built without its profile. Make it anew after larger changes of lua/, api.c, native.c, sprite.c.
#   sh test/run.sh && sh tools/pgo.sh [more folders laid out as rom:/ with heavy mods in mods/ ...]
# Needs clang with its profile runtime (Ubuntu: libclang-rt-18-dev).
set -e
cd "$(dirname "$0")/.."
B=build/host; W=build/pgo; rm -rf $W; mkdir -p $W
for f in lua/*.c libc/libc.c src/main.c src/api.c src/sprite.c src/keyboard.c src/native.c src/modfs.c src/font.c src/luaheap.c src/shader.c src/overlap.c src/vector.c src/json.c src/pcx.c test/host_test.c; do echo $f; done |
  xargs -P4 -I{} sh -c 'clang -O2 -g -std=gnu11 -fprofile-instr-generate -isystem libc/include -Ilua -I'$B' -DLUA_COMPAT_5_2 -DISAACLUA_HOST_TEST -w -Wno-implicit-function-declaration -c {} -o '$W'/$(echo {} | tr / _).o'
clang -fprofile-instr-generate $W/*.o -o $W/host -lm
run() { n=$((n + 1)); LLVM_PROFILE_FILE=$W/$n.profraw "$@" > /dev/null 2>&1 || echo "failed: $*"; }
n=0
run $W/host $B/rom
for t in eid trs ebb vcr gt ai mcm dr shaders; do run $W/host $B/rom_$t $t; done
for r in $B/rom_mcm $B/rom_trs $B/rom_dr "$@"; do run $W/host "$r" perf 200; done
# a late floor: many items, a full room (perf_late in test/host_test.c)
for r in "$@"; do PERF_ITEMS=160 PERF_ENTS=120 run $W/host "$r" perf 200; done
llvm-profdata merge -o tools/lua.profdata $W/*.profraw
llvm-profdata show tools/lua.profdata | tail -4
