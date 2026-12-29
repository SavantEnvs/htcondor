#!/usr/bin/env bash
#
# mayhem/test.sh — RUN the test programs mayhem/build.sh built with normal flags (no sanitizers):
#   1. upstream's condor_unit_tests (1500+ checks of condor_utils: args, env, regex, dagman parser, ...)
#   2. upstream's classad_unit_tester (ClassAd parsing, evaluation, collections)
#   3. htcondor_selftest (mayhem/selftest.cpp): known-answer checks for the exact entry points the fuzz
#      targets drive (ClassAd formats incl. JSON/XML, config macro expansion, submit-file queue), which
#      upstream's suites cover only thinly.
# Counts come from each program's own output, so a program that does nothing yields no counts and fails.
# Not run: src/classad/classad_functional_tester with functional_tests.txt. That script is stale upstream
# (60 of its checks fail on the unmodified source, and no upstream build or CI step runs it).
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

export CONDOR_CONFIG=ONLY_ENV
B="$SRC/_build/test/src"
LD_LIBRARY_PATH="$B/classad:$(dirname "$(ls "$B"/condor_utils/libcondor_utils_*.so | head -1)")"
export LD_LIBRARY_PATH
passed=0; failed=0

# 1) condor_unit_tests
bin="$B/condor_tests/condor_unit_tests"
[ -x "$bin" ] || { echo "missing $bin: mayhem/build.sh must build it" >&2; emit_ctrf htcondor 0 1; exit 1; }
wd="$(mktemp -d)"; cp -r "$SRC/src/condor_unit_tests/." "$wd/" 2>/dev/null
out="$(cd "$wd" && timeout 900 "$bin" 2>&1 </dev/null)"; rc=$?
rm -rf "$wd"
printf '%s\n' "$out" | tail -15
p=$(printf '%s\n' "$out" | sed -n 's/^ *Passed Unit Tests: *//p' | tail -1)
f=$(printf '%s\n' "$out" | sed -n 's/^ *Failed Unit Tests: *//p' | tail -1)
a=$(printf '%s\n' "$out" | sed -n 's/^ *Aborted Unit Tests: *//p' | tail -1)
if [ -z "$p" ] || [ "${p:-0}" -lt 1000 ]; then f=$(( ${f:-0} + 1 )); p=${p:-0}; fi
[ "$rc" -eq 0 ] || f=$(( ${f:-0} + 1 ))
passed=$(( passed + p )); failed=$(( failed + ${f:-0} + ${a:-0} ))

# 2) classad_unit_tester
bin="$B/condor_tests/classad_unit_tester"
[ -x "$bin" ] || { echo "missing $bin: mayhem/build.sh must build it" >&2; emit_ctrf htcondor 0 1; exit 1; }
out="$(cd "$SRC/src/classad" && timeout 900 "$bin" -all 2>&1 </dev/null)"; rc=$?
printf '%s\n' "$out" | tail -5
n=$(printf '%s\n' "$out" | sed -n 's/^ *\([0-9][0-9]*\) tests *$/\1/p' | tail -1)
if printf '%s\n' "$out" | grep -q '^Finished with no errors' && [ "${n:-0}" -ge 100 ] && [ "$rc" -eq 0 ]; then
  passed=$(( passed + n ))
else
  failed=$(( failed + 1 )); passed=$(( passed + ${n:-0} ))
fi

# 3) self test
bin="$SRC/htcondor_selftest"
[ -x "$bin" ] || { echo "missing $bin: mayhem/build.sh must build it" >&2; emit_ctrf htcondor 0 1; exit 1; }
out="$("$bin" 2>&1)"; rc=$?
printf '%s\n' "$out" | tail -5
p=$(printf '%s\n' "$out" | grep -c '^PASS ')
f=$(printf '%s\n' "$out" | grep -c '^FAIL ')
printf '%s\n' "$out" | grep -q '^RESULT passed=' || f=$((f + 1))
[ "$rc" -eq 0 ] || f=$((f + 1))
[ "$p" -ge 15 ] || f=$((f + 1))
passed=$(( passed + p )); failed=$(( failed + f ))

emit_ctrf htcondor-unit-tests "$passed" "$failed" 0
