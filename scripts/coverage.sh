#!/usr/bin/env bash
# Build with coverage instrumentation, run the tests, and print a report.
# Usage: scripts/coverage.sh [--html]
#   --html  also write an annotated HTML report.
#
# Clang (incl. AppleClang) uses source-based coverage via llvm-cov; GCC falls
# back to gcov. Coverage is reported for include/actree and src only.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
BUILD=build-coverage

# Prefer xcrun's llvm tools on macOS, then a plain PATH lookup.
if command -v xcrun >/dev/null 2>&1 && xcrun --find llvm-cov >/dev/null 2>&1; then
  LLVM_COV="xcrun llvm-cov"
  LLVM_PROFDATA="xcrun llvm-profdata"
elif command -v llvm-cov >/dev/null 2>&1; then
  LLVM_COV="llvm-cov"
  LLVM_PROFDATA="llvm-profdata"
else
  LLVM_COV=""
fi

cmake -S . -B "$BUILD" -DACTREE_COVERAGE=ON -DCMAKE_BUILD_TYPE=Debug >/dev/null
cmake --build "$BUILD" -j >/dev/null

TEST_BIN="$BUILD/actree_tests"
IGNORE='(_deps/|/tests/|googletest)'
SOURCES=("$ROOT/include" "$ROOT/src")

if [ -z "$LLVM_COV" ]; then
  # GCC / gcov path: run the tests so .gcda files are produced.
  ctest --test-dir "$BUILD" --output-on-failure >/dev/null
  echo "llvm-cov not found. .gcda data is under $BUILD/; run gcov or lcov on it."
  exit 0
fi

# Clang source-based coverage: one run of the whole suite -> one profraw.
LLVM_PROFILE_FILE="$BUILD/actree.profraw" "$TEST_BIN" >/dev/null
$LLVM_PROFDATA merge -sparse "$BUILD/actree.profraw" -o "$BUILD/actree.profdata"

echo "=== Coverage: include/actree and src ==="
$LLVM_COV report "$TEST_BIN" -instr-profile="$BUILD/actree.profdata" \
  -ignore-filename-regex="$IGNORE" "${SOURCES[@]}"

$LLVM_COV show "$TEST_BIN" -instr-profile="$BUILD/actree.profdata" \
  -ignore-filename-regex="$IGNORE" "${SOURCES[@]}" >"$BUILD/coverage.txt"
echo
echo "Line-annotated report: $BUILD/coverage.txt"

if [ "${1:-}" = "--html" ]; then
  $LLVM_COV show "$TEST_BIN" -instr-profile="$BUILD/actree.profdata" \
    -ignore-filename-regex="$IGNORE" -format=html \
    -output-dir="$BUILD/coverage-html" "${SOURCES[@]}"
  echo "HTML report: $BUILD/coverage-html/index.html"
fi
