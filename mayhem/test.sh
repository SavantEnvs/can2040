#!/usr/bin/env bash
#
# mayhem/test.sh - run the can2040 known-answer selftest (built by mayhem/build.sh) for the
# RP2040 and RP2350 builds. Upstream ships no tests; mayhem/harness/selftest.c encodes CAN frames
# independently (CRC-15, bit stuffing) and checks that the driver receives exactly those messages,
# rejects a corrupted CRC, puts the same stuffed bits into the tx fifo when transmitting, and
# confirms a looped-back transmit. Each "ok N name" line is a passed test; the expected count is
# fixed, so a selftest that prints nothing (or fewer lines) fails.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

EXPECTED=14   # checks per selftest binary
passed=0; failed=0
for t in selftest selftest_rp2350; do
  bin="$SRC/mayhem/build/bin/$t"
  if [ ! -x "$bin" ]; then
    echo "missing $bin - run mayhem/build.sh first" >&2
    failed=$((failed + EXPECTED)); continue
  fi
  out="$("$bin" 2>&1)"; rc=$?
  echo "$out" | sed "s/^/[$t] /"
  p=$(printf '%s\n' "$out" | grep -c '^ok [0-9]')
  f=$(printf '%s\n' "$out" | grep -c '^not ok [0-9]')
  # anything missing from the expected set (crash, early exit, no output) counts as failed
  missing=$(( EXPECTED - p - f )); [ "$missing" -gt 0 ] || missing=0
  [ "$rc" -eq 0 ] || [ "$f" -gt 0 ] || [ "$missing" -gt 0 ] || f=$((f + 1))
  passed=$((passed + p)); failed=$((failed + f + missing))
done
emit_ctrf "can2040-selftest" "$passed" "$failed"
