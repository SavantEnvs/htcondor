#!/usr/bin/env bash
#
# mayhem/build.sh — build the htcondor fuzz harnesses and the known-answer self test.
# Runs in /mayhem as `mayhem`; re-runnable and offline (every dependency is an apt -dev package).
#
# 1. libcondor_utils + libclassad built from upstream with $SANITIZER_FLAGS + SanCov (fuzzer-no-link).
# 2. harnesses: libFuzzer ones (each also linked with the run-once standalone driver) and the file-input
#    targets fuzz_classad_log and fuzz_dagman_parse (the library exit()s on bad input there).
# 3. a second, NORMAL-flags build of the same libraries for mayhem/selftest.cpp (what test.sh runs).
set -euo pipefail

[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

SRC="${SRC:-/mayhem}"
cd "$SRC"

# _build/ is covered by upstream's .gitignore (/_build/), so `git clean -ffdX` removes it.
FUZZ_BUILD="$SRC/_build/fuzz"
TEST_BUILD="$SRC/_build/test"

CMAKE_COMMON=(
  -G Ninja -DCMAKE_BUILD_TYPE=Release
  -DWITH_PYTHON_BINDINGS=OFF -DBUILD_TESTING=OFF -DWANT_CONTRIB=OFF -DWITH_BOINC=OFF
  -DWITH_GLOBUS=OFF -DWITH_CREAM=OFF -DWITH_LIBVIRT=OFF -DWITH_VOMS=OFF -DWITH_DOCS=OFF
)

# 1) sanitized + instrumented libraries
# CondorConfigure.cmake turns any CMAKE_BUILD_TYPE into RelWithDebInfo ("-O2 -g3 -DNDEBUG") unless -D_DEBUG=ON,
# which selects the Debug type (plain "-g", no -DNDEBUG); -O1 is added back here so the fuzzer stays fast.
# The asserts of the fuzzed code therefore stay on; -gdwarf-3 keeps DWARF at version 3.
FUZZ_FLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS -O1 -UNDEBUG"
cmake -S "$SRC" -B "$FUZZ_BUILD" "${CMAKE_COMMON[@]}" -D_DEBUG=ON \
      -DCMAKE_C_FLAGS="$FUZZ_FLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_FLAGS"
cmake --build "$FUZZ_BUILD" -j"$MAYHEM_JOBS" --target condor_utils_s classads

# 3) normal-flags build: the libraries for the self test plus upstream's own test programs
#    (BUILD_TESTING=ON; the fuzz build above keeps it OFF)
cmake -S "$SRC" -B "$TEST_BUILD" "${CMAKE_COMMON[@]}" -DBUILD_TESTING=ON \
      -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build "$TEST_BUILD" -j"$MAYHEM_JOBS" --target condor_utils_s classads \
      classad_unit_tester classad_functional_tester condor_unit_tests

INCS() { # $1 = build dir
  echo -I"$SRC/src/condor_includes" -I"$1/src/condor_includes" -I"$SRC/src/condor_utils" -I"$1/src/condor_utils" \
       -I"$SRC/src/condor_daemon_core.V6" -I"$SRC/src/condor_daemon_client" -I"$SRC/src/ccb" -I"$SRC/src/condor_io" \
       -I"$SRC/src/h" -I"$1/src/h" -I"$1/src/classad" -I"$SRC/src/classad" -I"$SRC/src/safefile"
}
DEFS=(-std=c++23 -DHAVE_CONFIG_H -DLINUX=1 -DX86_64=X86_64 -DUNIX)
SYSLIBS=(-lpcre2-8 -lssl -lcrypto -lz -ldl -lpthread -lcap -luuid -lresolv -lsqlite3)
libs() { echo "$1"/src/condor_utils/libcondor_utils_*.a "$1"/src/classad/libclassad.a; }

# 2) harnesses
OBJ="$SRC/_build/obj"; mkdir -p "$OBJ"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$OBJ/lsan_off.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" -c mayhem/link_stubs.cpp -o "$OBJ/link_stubs.o"
$CC  $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/standalone_main.o"

build_harness() { # name source
  local name="$1" src="$2"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" $(INCS "$FUZZ_BUILD") $LIB_FUZZING_ENGINE "$src" \
       "$OBJ/lsan_off.o" "$OBJ/link_stubs.o" $(libs "$FUZZ_BUILD") "${SYSLIBS[@]}" -o "$SRC/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" $(INCS "$FUZZ_BUILD") "$src" "$OBJ/standalone_main.o" \
       "$OBJ/lsan_off.o" "$OBJ/link_stubs.o" $(libs "$FUZZ_BUILD") "${SYSLIBS[@]}" -o "$SRC/$name-standalone"
}
build_harness config_fuzzer          src/condor_utils/config_fuzzer.cpp   # upstream's driver, unchanged
build_harness classad_fuzzer         src/classad/fuzzer.cpp               # upstream's driver, unchanged
build_harness fuzz_classad_formats   mayhem/fuzz_classad_formats.cpp
build_harness fuzz_submit            mayhem/fuzz_submit.cpp
# file-input target (no libFuzzer): the library exit()s on a corrupt log, see the harness header
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" $(INCS "$FUZZ_BUILD") mayhem/fuzz_classad_log.cpp \
     "$OBJ/lsan_off.o" "$OBJ/link_stubs.o" $(libs "$FUZZ_BUILD") "${SYSLIBS[@]}" -o "$SRC/fuzz_classad_log"
build_harness fuzz_cedar_decode      mayhem/fuzz_cedar_decode.cpp
build_harness fuzz_ccb_request       mayhem/fuzz_ccb_request.cpp

# file-input target: DAGMan's .dag parser. condor_dagman is an executable (its sources are not in a
# library), so the parser's own sources are compiled here with the fuzz flags; dagman_main.cpp and
# dagman_commands.cpp (the daemon's main loop) are not part of the parse path and are left out.
DAGOBJ="$SRC/_build/dag"; mkdir -p "$DAGOBJ"
for f in parse dag dagman_classad dagman_metrics dagman_submit debug edge node jobstate_log script scriptQ; do
  $CXX $FUZZ_FLAGS "${DEFS[@]}" $(INCS "$FUZZ_BUILD") -I"$SRC/src/condor_dagman" \
       -c "$SRC/src/condor_dagman/$f.cpp" -o "$DAGOBJ/$f.o"
done
$CXX $FUZZ_FLAGS "${DEFS[@]}" $(INCS "$FUZZ_BUILD") -I"$SRC/src/condor_dagman" \
     -c mayhem/fuzz_dagman_parse.cpp -o "$DAGOBJ/harness.o"
$CXX $FUZZ_FLAGS "$DAGOBJ"/*.o "$OBJ/lsan_off.o" "$OBJ/link_stubs.o" $(libs "$FUZZ_BUILD") "${SYSLIBS[@]}" \
     -o "$SRC/fuzz_dagman_parse"

# 3) self test, normal flags
$CXX -O1 $COVERAGE_FLAGS "${DEFS[@]}" $(INCS "$TEST_BUILD") mayhem/selftest.cpp mayhem/link_stubs.cpp \
     $(libs "$TEST_BUILD") "${SYSLIBS[@]}" -o "$SRC/htcondor_selftest"
