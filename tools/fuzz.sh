#!/bin/sh
# Every API function and field with wrong arguments, and every callback with wrong results (test/apichk): a mod's mistake may be a
# Lua error, never a crash or a hang.   sh test/run.sh && sh tools/fuzz.sh      (a minute; uses run.sh's build/host/host_test)
cd "$(dirname "$0")/.."
H=$PWD/build/host/host_test; W=${TMPDIR:-/tmp}/isaaclua_fuzz; rm -rf $W; mkdir -p $W; export ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1
rom() { mkdir -p $W/$1/mods; cp -r test/apichk/* $W/$1/mods/; }
N=2800; P=12
for k in $(seq 0 $((P - 1))); do rom r$k; echo "$W/r$k $((k * N / P + 1)) $(((k + 1) * N / P))"; done |
  xargs -P4 -L1 sh -c "$H"' $0 fuzz $1 $2 > $0.out 2>&1 || echo "failed: $0.out"'
grep -h "CRASH" $W/r*.out
for k in $(seq 1 24); do rom c$k; echo "$k $W/c$k"; done | xargs -P4 -L1 sh -c "FUZZ_RETURNS=\$0 $H"' $1 any > $1.out 2>&1 || echo "failed: $1.out"'
! grep -qh "CRASH" $W/r*.out && echo "fuzz ok"
