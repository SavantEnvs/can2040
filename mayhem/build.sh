#!/usr/bin/env bash
#
# mayhem/build.sh - build the can2040 fuzz harnesses and the selftest.
#
# can2040 is a single C file (src/can2040.c) for the RP2040/RP2350 PIO; upstream has no host build.
# It is compiled here for the host against mayhem/stub/hardware/* (Pico SDK register headers
# backed by the simulated PIO in mayhem/harness/can2040_sim.c). The only host change is the ARM
# barrier instruction in __DMB() ("dmb 0xF"), dropped in a generated copy under mayhem/build/
# whose #line directive keeps debug info and sanitizer reports pointing at src/can2040.c.
#
# Targets (binaries in /mayhem/mayhem/build/bin, plus a -standalone reproducer each):
#   fuzz_can2040          rx path, RP2040 build
#   fuzz_can2040_rp2350   rx path, -DPICO_RP2350 build (rp2350 unstuffing/stuffing, pio2, gpiobase)
#   fuzz_can2040_loopback self-transmit loopback, RP2040 build
# Test: selftest, selftest_rp2350 (normal flags), run by mayhem/test.sh.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
B="$SRC/mayhem/build"
mkdir -p "$B/bin"

# Host copy of the driver: identical to src/can2040.c except the ARM-only "dmb 0xF" barrier.
{ printf '#line 1 "%s/src/can2040.c"\n' "$SRC"; sed 's/"dmb 0xF"/""/' src/can2040.c; } > "$B/can2040_host.c.tmp"
mv "$B/can2040_host.c.tmp" "$B/can2040_host.c"

INC=(-I"$SRC/mayhem/stub" -I"$SRC/src" -I"$SRC/mayhem/harness")
# Two UBSan checks are relaxed for can2040.c only (shift, signed-integer-overflow): the driver is
# written for Cortex-M, where a register shift by >= 32 yields 0 (unstuf_pull_bits on rp2350) and
# '(1 << 31) - 1' wraps to the intended 0x7fffffff mask (bs_finalize, can2040.c:741). Both are hit
# within seconds on every target, so halting on them would leave nothing else fuzzed. ASan and
# every other UBSan check stay on and halting; the harness/simulator code keeps the full set.
LIBFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -O1"
[ -z "$SANITIZER_FLAGS" ] || LIBFLAGS="$LIBFLAGS -fno-sanitize=shift,signed-integer-overflow"
FUZZ_COV="-fsanitize=fuzzer-no-link"

$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$B/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"

build_target() { # name harness.c extra-defines...
  local name="$1" harness="$2"; shift 2
  local o="$B/obj-$name"; mkdir -p "$o"
  $CC $LIBFLAGS $FUZZ_COV "$@" "${INC[@]}" -c "$B/can2040_host.c" -o "$o/can2040.o"
  $CC $SANITIZER_FLAGS $DEBUG_FLAGS -O1 $FUZZ_COV "$@" "${INC[@]}" -c "$SRC/mayhem/harness/can2040_sim.c" -o "$o/sim.o"
  $CC $SANITIZER_FLAGS $DEBUG_FLAGS -O1 $FUZZ_COV "$@" "${INC[@]}" -c "$SRC/mayhem/harness/$harness" -o "$o/harness.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$o/harness.o" "$o/sim.o" "$o/can2040.o" "$B/lsan_off.o" -o "$B/bin/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/standalone_main.o" "$o/harness.o" "$o/sim.o" "$o/can2040.o" "$B/lsan_off.o" -o "$B/bin/$name-standalone"
}
build_target fuzz_can2040 fuzz_can2040.c
build_target fuzz_can2040_rp2350 fuzz_can2040.c -DPICO_RP2350
build_target fuzz_can2040_loopback fuzz_can2040_loopback.c

# Selftest (the test.sh oracle) with normal flags, no sanitizers.
for v in rp2040 rp2350; do
  def=(); [ "$v" = rp2040 ] || def=(-DPICO_RP2350)
  out="$B/bin/selftest"; [ "$v" = rp2040 ] || out="$B/bin/selftest_rp2350"
  $CC -O2 $COVERAGE_FLAGS "${def[@]}" "${INC[@]}" "$B/can2040_host.c" \
      "$SRC/mayhem/harness/can2040_sim.c" "$SRC/mayhem/harness/selftest.c" -o "$out"
done
echo "built: $(ls "$B/bin" | tr '\n' ' ')"
