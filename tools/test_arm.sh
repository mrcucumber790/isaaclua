#!/bin/sh
# The host test as aarch64 code with the optimisation flags of build.sh (FAST), under qemu: checks what the compiler makes of the
# interpreter and the binding layer for the console's processor.   sh test/run.sh && sh tools/test_arm.sh
# Needs qemu-aarch64-static and libc6-dev-arm64-cross, gcc-aarch64-linux-gnu.
set -e
cd "$(dirname "$0")/.."
B=build/host; W=build/arm; rm -rf $W; mkdir -p $W
FAST=$(sed -n 's/^FAST="\(.*\)"$/\1/p' build.sh)
C="--target=aarch64-linux-gnu -march=armv8-a -mtune=cortex-a57 -mno-outline-atomics -fno-math-errno -O2 -g -std=gnu11 -isystem libc/include -Ilua -I$B -DLUA_COMPAT_5_2 -DISAACLUA_HOST_TEST -w -Wno-implicit-function-declaration"
{ for f in lua/*.c src/api.c src/sprite.c src/native.c src/luaheap.c src/vector.c src/json.c src/pcx.c; do echo "$FAST -c $f"; done
  for f in libc/libc.c src/main.c src/keyboard.c src/modfs.c src/font.c src/shader.c src/overlap.c test/host_test.c; do echo "-c $f"; done; } |
  xargs -P4 -d '\n' -I{} sh -c 'l="{}"; f=${l##* }; clang '"$C"' $l -o '$W'/$(echo $f | tr / _).o'
clang --target=aarch64-linux-gnu -fuse-ld=lld -static $W/*.o -o $W/host -lm
for t in "" eid trs ebb vcr gt ai mcm dr shaders; do
  if qemu-aarch64-static $W/host $B/rom${t:+_$t} $t > $W/out_$t.txt 2>&1 && ! grep -q '^FAIL' $W/out_$t.txt; then echo "ok ${t:-mods}"
  else echo "FAILED ${t:-mods}: $W/out_$t.txt"; bad=1; fi
done
exit ${bad:-0}
